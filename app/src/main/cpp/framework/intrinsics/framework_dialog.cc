// Dialog 窗口面实现（见 framework/intrinsics/framework_dialog.h）。
//
// 与 AOSP 的差异（单窗口 VM 口径）：Dialog 不是 WindowManager 真实子窗口，
// 而是「以会话内容根为逻辑屏幕」的叠加窗口根；布局由 VM 直接执行
// measure/layout，快照携带 kPropWindowDim 表达 dim，宿主 UI 桥负责物化叠加层。
//
// 【GMP 多 Carrier】窗口登记表（Registry）与宿主视图尺寸（g_host_*）、探针
// 弹层（g_probe_dialog）已由 thread_local 改为进程级共享：假定同一进程同一
// 时刻只有一个活跃 VM 会话（AppProcessManager 只有单个 active_id_），各
// Carrier 线程共用同一份弹层登记。登记表用 g_dialog_mu 保护，宿主视图态用
// g_ctx_state_mutex 保护（声明见 framework/intrinsics/framework_api/misc.h）；锁内不调用会
// 回调 guest/GC 的函数——布局与 GC 标记都在快照上做。
#include "framework/intrinsics/framework_dialog.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core/builtins_api/common.h"
#include "core/builtins_api/unsafe.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_builtins.h"
#include "core/gc.h"
#include "core/session_data.h"
#include "core/scope_state.h"
#include "core/interpreter.h"
#include "framework/view_root_runtime.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

namespace nestvm::runtime {
using namespace object_access;

namespace {

constexpr int kMatchParent = -1;
constexpr int kWrapContent = -2;
// 对话框与屏幕边缘的最小留白（guest 像素；540x960@320dpi 下约 10dp）。
constexpr int kDialogMargin = 32;
// View.MeasureSpec 模式位。
constexpr int kModeExactly = 0x40000000;
constexpr int kModeAtMost = 0x80000000;
// android.view.Gravity 常量（公开值）。
constexpr int kGravityCenter = 17;
constexpr int kGravityCenterHorizontal = 1;
constexpr int kGravityCenterVertical = 16;
constexpr int kGravityTop = 48;
constexpr int kGravityBottom = 80;
constexpr int kGravityLeft = 3;
constexpr int kGravityRight = 5;
constexpr int kGravityStart = 0x00800003;
constexpr int kGravityEnd = 0x00800005;

struct DialogEntry {
  VMState* owner = nullptr;
  // AOSP WindowManager：Dialog/Popup 窗口 token 绑定到创建它的 Activity，
  // Activity 进入后台（被新 Activity 覆盖）时其窗口不可见，恢复前台再现。
  VObject* owner_activity = nullptr;
  VObject* dialog = nullptr;
  VObject* window = nullptr;
  VObject* content = nullptr;
  int32_t width = kWrapContent;
  int32_t height = kWrapContent;
  int32_t gravity = -1;
  float dim = 0.6f;
  // PopupWindow 叠加层：kind=1 时 (x,y) 为 guest 坐标定位，token 为宿主弹层
  // 桥身份（外点关闭回灌）。
  int32_t kind = 0;
  int32_t x = 0;
  int32_t y = 0;
  uint32_t token = 0;
};

void RegisterGuestWindow(VMState& state, DialogEntry& entry) {
  nestvm::framework::WindowManagerRuntime& windows =
      nestvm::framework::WindowManagerFor(state);
  const nestvm::session::AppWindowType type =
      entry.kind == 1 ? nestvm::session::AppWindowType::kPopup
                      : nestvm::session::AppWindowType::kDialog;
  windows.RegisterWindow(entry.content, type, entry.token,
                         static_cast<uint32_t>(state.guest.services.vm_process_id));
  windows.SetVisibility(entry.content, true);
  if (type == nestvm::session::AppWindowType::kDialog) {
    windows.SetFocus(entry.content, true);
  }
}

// 每 VMState 一份的 Dialog 窗口登记表/宿主视图态（多 AppProcess 常驻时隔离）。
struct DialogSessionState {
  std::mutex mu;
  std::vector<DialogEntry> registry;
  // Dialog 宿主事件 token：与 guest PopupWindow 的 next_popup_token 低值区间
  // 分开，避免 nativeDispatchPopupEvent(token,1,0) 误命中另一类弹层。
  std::atomic<uint32_t> next_dialog_token{1};
  // 宿主视图态（锁 = g_ctx_state_mutex）。
  VObject* host_content = nullptr;
  VObject* probe_dialog = nullptr;
  int32_t host_width = 720;
  int32_t host_height = 1280;
};

inline DialogSessionState& DialogState() {
  return SessionData<DialogSessionState>();
}

#define g_dialog_mu (DialogState().mu)
#define g_next_dialog_token (DialogState().next_dialog_token)
#define g_host_content (DialogState().host_content)
#define g_probe_dialog (DialogState().probe_dialog)
#define g_host_width (DialogState().host_width)
#define g_host_height (DialogState().host_height)

std::vector<DialogEntry>& Registry() { return DialogState().registry; }

uint32_t NextDialogToken() {
  uint32_t token = 0;
  do {
    token = 0x80000000u |
            (g_next_dialog_token.fetch_add(1, std::memory_order_relaxed) &
             0x7FFFFFFFu);
  } while (token == 0u || token == 0xFFFFFFFFu);
  return token;
}

int32_t FieldI(VObject* o, const char* name, int32_t fallback) {
  if (o == nullptr || o->klass == nullptr) return fallback;
  VField* f = FindInstanceField(o->klass, name);
  return f != nullptr ? GetIField(o, f->offset) : fallback;
}

int32_t MakeSpec(int32_t size, int32_t mode) {
  if (size < 0) size = 0;
  return mode | (size & 0x3FFFFFFF);
}

int32_t DialogHostWidth() {
  VObject* content = nullptr;
  int32_t width = 0;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    content = g_host_content;
    width = g_host_width;
  }
  if (content != nullptr && content->klass != nullptr) {
    int32_t w = FieldI(content, "mRight", 0) - FieldI(content, "mLeft", 0);
    if (w > 0) return w;
  }
  return width > 0 ? width : 720;
}

int32_t DialogHostHeight() {
  VObject* content = nullptr;
  int32_t height = 0;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    content = g_host_content;
    height = g_host_height;
  }
  if (content != nullptr && content->klass != nullptr) {
    int32_t h = FieldI(content, "mBottom", 0) - FieldI(content, "mTop", 0);
    if (h > 0) return h;
  }
  return height > 0 ? height : 1280;
}

void Diag(const char* what, const std::string& detail) {
#if defined(__ANDROID__)
  __android_log_print(ANDROID_LOG_INFO, "NestVmDialog", "%s %s", what, detail.c_str());
#else
  (void)what;
  (void)detail;
#endif
}

// GC 外部根：窗口登记表是 dialog/content 的唯一 C++ 侧强引用（AOSP 由
// WindowManager 持有；本 VM 由该表持有），不登记会被 GC 回收。
void MarkDialogRoots(void* ctx, nestvm::gc::ExternalMarkFn mark, void* mark_ctx) {
  auto* state = static_cast<VMState*>(ctx);
  if (state == nullptr) return;
  // 快照后标记：锁内不得调用 GC 回调（避免与登记路径互锁）；GC 只针对该
  // VMState 的 Heap，登记表也按 owner 过滤，不触碰其他 AppProcess 会话。
  std::vector<DialogEntry> snapshot;
  {
    DialogSessionState& ds = SessionDataFor<DialogSessionState>(state);
    std::lock_guard<std::mutex> lk(ds.mu);
    for (const auto& e : ds.registry) {
      if (e.owner == state) snapshot.push_back(e);
    }
  }
  for (auto& e : snapshot) {
    if (e.dialog != nullptr) mark(mark_ctx, e.dialog);
    if (e.content != nullptr) mark(mark_ctx, e.content);
  }
}

void EnsureDialogRootsRegistered(VMState& state) {
  if (state.heap != nullptr) {
    nestvm::gc::AddExternalRootVisitorForHeap(state.heap, &MarkDialogRoots, &state);
  }
}

// 单个窗口的 measure/layout（Window 宽高意图 -> spec；默认居中）。
// PopupWindow 叠加层：不带 dim + 不收窄留白，位置取登记时的 guest 坐标
// （AOSP showAsDropDown/showAtLocation 的锚定结果），越界时向屏幕内侧收。
void LayoutOne(VMState& state, DialogEntry& e, bool force_layout = false) {
  if (e.content == nullptr || e.content->klass == nullptr) return;
  const int32_t host_w = DialogHostWidth();
  const int32_t host_h = DialogHostHeight();
  const bool is_popup = e.kind == 1;
  const int32_t margin = is_popup ? 8 : kDialogMargin;
  // 非 Popup 的 Dialog 窗口（如底部 sheet，windowIsFloating=false/宽 match_parent）
  // 按全屏可用区域测量，由内容根自身的 layout_width/height 决定收窄；此前
  // 无条件扣掉 32px 边距会让 match_parent 的底部 sheet 恒窄 64px（直装 480，
  // VM 416），右对齐的关闭按钮/底部渐变背景随之错位。
  const int32_t avail_w = is_popup ? std::max(1, host_w - 2 * margin) : std::max(1, host_w);
  const int32_t avail_h = is_popup ? std::max(1, host_h - 2 * margin) : std::max(1, host_h);

  // AOSP ViewRootImpl：窗口 LayoutParams=WRAP_CONTENT 时 decor 以 AT_MOST 测量，
  // decor 子根按自身 LayoutParams（固定 dp/px）以 EXACTLY 测量——固定尺寸的
  // 居中弹窗（如 291dp 卡片）因此得到设计宽度，而不是被 AT_MOST 撑满父宽。
  // 此前直接对内容根 measure(AT_MOST) 忽略了根自身 LP，match_parent 子项撑满。
  int32_t root_lp_w = 0;
  int32_t root_lp_h = 0;
  if (e.width == kWrapContent || e.height == kWrapContent) {
    VObject* lp = nullptr;
    if (VField* lpf = FindInstanceField(e.content->klass, "mLayoutParams")) {
      ObjHeader* ref = GetRefField(e.content, lpf->offset);
      if (ref != nullptr) lp = reinterpret_cast<VObject*>(ref);
    }
    if (lp != nullptr && lp->klass != nullptr) {
      if (e.width == kWrapContent) root_lp_w = FieldI(lp, "width", 0);
      if (e.height == kWrapContent) root_lp_h = FieldI(lp, "height", 0);
    }
  }
  int32_t width_spec_mode = kModeAtMost;
  int32_t width_size = avail_w;
  if (e.width == kMatchParent) {
    width_spec_mode = kModeExactly;
    width_size = avail_w;
  } else if (e.width > 0 || root_lp_w > 0) {
    width_spec_mode = kModeExactly;
    width_size = std::min(e.width > 0 ? e.width : root_lp_w, avail_w);
  }
  int32_t height_spec_mode = kModeAtMost;
  int32_t height_size = avail_h;
  if (e.height == kMatchParent) {
    height_spec_mode = kModeExactly;
    height_size = avail_h;
  } else if (e.height > 0 || root_lp_h > 0) {
    height_spec_mode = kModeExactly;
    height_size = std::min(e.height > 0 ? e.height : root_lp_h, avail_h);
  }

  // AOSP WindowManager.relayoutWindow 走 ViewRootImpl.performTraversals：
  // 窗口 LayoutParams 变更（如 show 后 setAttributes）会让根 View 进入
  // FORCE_LAYOUT，即使新 spec 的 EXACTLY 尺寸与旧的 AT_MOST 测量尺寸相同，
  // View.measure 也必须重新 onMeasure（否则 AT_MOST 下塌缩的子项不会展开）。
  if (force_layout) {
    CallVirtual(state, e.content, "forceLayout", {}, "V", nullptr, 0, nullptr);
    if (state.HasPendingException()) state.ClearException();
  }
  Value margins[2] = {};
  margins[0].i = MakeSpec(width_size, width_spec_mode);
  margins[1].i = MakeSpec(height_size, height_spec_mode);
  if (!CallVirtual(state, e.content, "measure", {"I", "I"}, "V", margins, 2, nullptr)) {
    if (state.HasPendingException()) state.ClearException();
    Diag("measure failed", "content=" + std::to_string(reinterpret_cast<uintptr_t>(e.content)));
    return;
  }
  int32_t cw = FieldI(e.content, "mMeasuredWidth", 0);
  int32_t ch = FieldI(e.content, "mMeasuredHeight", 0);
  if (cw <= 0) cw = width_size;
  if (ch <= 0) ch = height_size;
  cw = std::min(cw, host_w);
  ch = std::min(ch, host_h);

  const int32_t g = e.gravity;
  int32_t left;
  int32_t top;
  if (is_popup) {
    // 弹层按锚点坐标定位；只做屏幕内收边（AOSP 同样会移入屏幕）。
    left = e.x;
    top = e.y;
  } else if (g == kGravityLeft || g == kGravityStart) {
    left = kDialogMargin;
  } else if (g == kGravityRight || g == kGravityEnd) {
    left = host_w - cw - kDialogMargin;
  } else {
    left = (host_w - cw) / 2;
  }
  if (!is_popup) {
    if (g == kGravityTop) {
      top = kDialogMargin;
    } else if (g == kGravityBottom) {
      top = host_h - ch - kDialogMargin;
    } else {
      (void)kGravityCenter;
      (void)kGravityCenterHorizontal;
      (void)kGravityCenterVertical;
      top = (host_h - ch) / 2;
    }
  }
  left = std::max(0, std::min(left, host_w - cw));
  top = std::max(0, std::min(top, host_h - ch));

  Value bounds[4] = {};
  bounds[0].i = left;
  bounds[1].i = top;
  bounds[2].i = left + cw;
  bounds[3].i = top + ch;
  if (!CallVirtual(state, e.content, "layout", {"I", "I", "I", "I"}, "V", bounds, 4, nullptr)) {
    if (state.HasPendingException()) state.ClearException();
    Diag("layout failed", "content=" + std::to_string(reinterpret_cast<uintptr_t>(e.content)));
  } else {
    nestvm::framework::WindowManagerFor(state).UpdateBounds(
        e.content, left, top, left + cw, top + ch);
  }
}

}  // namespace

void ResetDialogWindowsForState(VMState* state) {
  DialogSessionState& ds = state != nullptr ? SessionDataFor<DialogSessionState>(state)
                                            : DialogState();
  {
    std::lock_guard<std::mutex> lock(ds.mu);
    ds.host_content = nullptr;
    ds.probe_dialog = nullptr;
    for (auto it = ds.registry.begin(); it != ds.registry.end();) {
      if (state == nullptr || it->owner == state) {
        it = ds.registry.erase(it);
      } else {
        ++it;
      }
    }
  }
}

void SetDialogHostView(VObject* content, int32_t width, int32_t height) {
  std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
  g_host_content = content;
  if (width > 0) g_host_width = width;
  if (height > 0) g_host_height = height;
}

int32_t GuestWindowWidth() { return DialogHostWidth(); }
int32_t GuestWindowHeight() { return DialogHostHeight(); }

Value VmDialogShow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 2 || args[0].ref == nullptr || args[1].ref == nullptr) return Value{};
  VObject* dialog = reinterpret_cast<VObject*>(args[0].ref);
  VObject* content = reinterpret_cast<VObject*>(args[1].ref);
  Diag("show dialog class=",
       std::string(dialog->klass != nullptr ? dialog->klass->descriptor : "?") + " content=" +
           (content->klass != nullptr ? content->klass->descriptor : "?"));
  DialogEntry entry;
  entry.owner = &state;
  entry.owner_activity = CurrentForegroundActivity();
  entry.dialog = dialog;
  entry.window = nullptr;
  if (dialog->klass != nullptr) {
    VField* win_field = FindInstanceFieldLit(dialog->klass, "mWindow");
    if (win_field != nullptr) {
      ObjHeader* win_ref = GetRefField(dialog, win_field->offset);
      if (win_ref != nullptr) entry.window = reinterpret_cast<VObject*>(win_ref);
    }
  }
  entry.content = content;
  entry.width = n >= 3 ? static_cast<int32_t>(args[2].i) : kWrapContent;
  entry.height = n >= 4 ? static_cast<int32_t>(args[3].i) : kWrapContent;
  entry.gravity = n >= 5 ? static_cast<int32_t>(args[4].i) : -1;
  entry.dim = n >= 6 ? args[5].f : 0.6f;
  entry.token = NextDialogToken();
  if (entry.dim < 0.0f) entry.dim = 0.0f;
  if (entry.dim > 1.0f) entry.dim = 1.0f;

  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    auto& reg = Registry();
    bool replaced = false;
    for (auto& e : reg) {
      if (e.owner == &state && (e.dialog == dialog || e.content == content)) {
        e = entry;
        replaced = true;
        break;
      }
    }
    if (!replaced) reg.push_back(entry);
  }
  RegisterGuestWindow(state, entry);
  EnsureDialogRootsRegistered(state);
  // AOSP WindowManager.addView -> ViewRootImpl.setView 语义：新窗口根在首次
  // measure/layout 前先 dispatchAttachedToWindow 整棵树（isAttachedToWindow()、
  // onAttachedToWindow()、Compose windowRecomposer 查找等都依赖此状态）。
  DispatchViewAttached(state, content, /*attached=*/true);
  // 布局在锁外做（LayoutOne 会回调 guest 代码）。
  std::vector<DialogEntry> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    snapshot = Registry();
  }
  for (auto& e : snapshot) {
    if (e.dialog == dialog) {
      LayoutOne(state, e, /*force_layout=*/true);
      break;
    }
  }
  // 窗口根出现/内容变化 -> 下一轮 traversal 重绘
  RequestGuestLayout(state);
  return Value{};
}

Value VmDialogUpdateWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 4 || args[0].ref == nullptr) return Value{};
  VObject* window = reinterpret_cast<VObject*>(args[0].ref);
  const int32_t width = static_cast<int32_t>(args[1].i);
  const int32_t height = static_cast<int32_t>(args[2].i);
  const int32_t gravity = static_cast<int32_t>(args[3].i);
  float dim = n >= 5 ? args[4].f : 0.0f;
  if (dim < 0.0f) dim = 0.0f;
  if (dim > 1.0f) dim = 1.0f;
  bool found = false;
  DialogEntry updated;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    for (auto& e : Registry()) {
      if (e.owner == &state && e.window == window) {
        if (e.width == width && e.height == height && e.gravity == gravity &&
            e.dim == dim) {
          found = true;
          break;
        }
        e.width = width;
        e.height = height;
        e.gravity = gravity;
        e.dim = dim;
        updated = e;
        found = true;
        break;
      }
    }
  }
  if (!found || updated.dialog == nullptr) return Value{};
  LayoutOne(state, updated, /*force_layout=*/true);
  RequestGuestLayout(state);
  return Value{};
}

Value VmDialogDismiss(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* dialog = reinterpret_cast<VObject*>(args[0].ref);
  bool removed = false;
  VObject* removed_content = nullptr;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    auto& reg = Registry();
    for (auto it = reg.begin(); it != reg.end(); ++it) {
      if (it->owner == &state && it->dialog == dialog) {
        removed_content = it->content;
        reg.erase(it);
        removed = true;
        break;
      }
    }
  }
  if (removed) {
    if (removed_content != nullptr) {
      DispatchViewAttached(state, removed_content, /*attached=*/false);
    }
    nestvm::framework::WindowManagerFor(state).RemoveWindow(removed_content);
    RequestGuestLayout(state);
  }
  return Value{};
}

size_t LayoutDialogWindows(VMState& state) {
  VObject* fg = CurrentForegroundActivity();
  std::vector<DialogEntry> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    for (const auto& e : Registry()) {
      if (e.owner != &state) continue;
      if (e.owner_activity != nullptr && fg != nullptr && e.owner_activity != fg) continue;
      snapshot.push_back(e);
    }
  }
  for (auto& e : snapshot) LayoutOne(state, e);
  return snapshot.size();
}

void ShowPopupWindow(VMState& state, VObject* popup, VObject* content, int32_t x, int32_t y,
                     int32_t width, int32_t height, uint32_t token) {
  if (popup == nullptr || content == nullptr) return;
  Diag("show popup class=",
       std::string(popup->klass != nullptr ? popup->klass->descriptor : "?") + " content=" +
           (content->klass != nullptr ? content->klass->descriptor : "?") + " at " +
           std::to_string(x) + "," + std::to_string(y) + " token=" + std::to_string(token));
  DialogEntry entry;
  entry.owner = &state;
  entry.owner_activity = CurrentForegroundActivity();
  entry.dialog = popup;
  entry.content = content;
  entry.width = width;
  entry.height = height;
  entry.dim = 0.0f;
  entry.kind = 1;
  entry.x = x;
  entry.y = y;
  entry.token = token;

  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    auto& reg = Registry();
    bool replaced = false;
    for (auto& e : reg) {
      if (e.owner == &state && (e.dialog == popup || e.content == content)) {
        e = entry;
        replaced = true;
        break;
      }
    }
    if (!replaced) reg.push_back(entry);
  }
  RegisterGuestWindow(state, entry);
  EnsureDialogRootsRegistered(state);
  // AOSP WindowManager.addView -> ViewRootImpl.setView 语义：新窗口根在首次
  // measure/layout 前先 dispatchAttachedToWindow 整棵树（isAttachedToWindow()、
  // onAttachedToWindow()、Compose windowRecomposer 查找等都依赖此状态）。
  DispatchViewAttached(state, content, /*attached=*/true);
  // 用登记后的条目布局（替换位置可能不在表尾）；锁外做（回调 guest 代码）。
  std::vector<DialogEntry> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    snapshot = Registry();
  }
  for (auto& e : snapshot) {
    if (e.dialog == popup) {
      LayoutOne(state, e, /*force_layout=*/true);
      break;
    }
  }
  RequestGuestLayout(state);
}

void DismissPopupWindow(VMState& state, VObject* popup) {
  if (popup == nullptr) return;
  bool removed = false;
  VObject* removed_content = nullptr;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    auto& reg = Registry();
    for (auto it = reg.begin(); it != reg.end(); ++it) {
      if (it->owner == &state && it->dialog == popup) {
        removed_content = it->content;
        reg.erase(it);
        removed = true;
        break;
      }
    }
  }
  if (removed) {
    if (removed_content != nullptr) {
      DispatchViewAttached(state, removed_content, /*attached=*/false);
    }
    nestvm::framework::WindowManagerFor(state).RemoveWindow(removed_content);
    Diag("dismiss popup", "content=" + std::to_string(reinterpret_cast<uintptr_t>(popup)));
    RequestGuestLayout(state);
  }
}

// 前台 Activity 切换后同步 Dialog/Popup 的窗口可见性与焦点：AOSP 中窗口 token
// 绑定创建它的 Activity，旧 Activity 被覆盖后其弹窗不可见且不接收输入；返回
// 到该 Activity 时恢复可见并重新取得焦点。
void SyncOwnerActivityWindowStates(VMState& state) {
  VObject* fg = CurrentForegroundActivity();
  auto& windows = nestvm::framework::WindowManagerFor(state);
  std::vector<DialogEntry> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    for (const auto& e : Registry()) {
      if (e.owner == &state) snapshot.push_back(e);
    }
  }
  VObject* top_focus_dialog = nullptr;
  for (const auto& e : snapshot) {
    bool visible = fg == nullptr || e.owner_activity == nullptr || e.owner_activity == fg;
    windows.SetVisibility(e.content, visible);
    if (!visible) {
      windows.SetFocus(e.content, false);
    } else if (e.kind == 0) {
      top_focus_dialog = e.content;
    }
  }
  if (fg != nullptr && top_focus_dialog != nullptr) {
    windows.SetFocus(top_focus_dialog, true);
  }
}

size_t CollectDialogWindows(DialogWindowInfo* out, size_t max, VMState* state) {
  if (out == nullptr || max == 0) return 0;
  VMState* owner = state != nullptr ? state : scope::CurrentVMState();
  VObject* fg = CurrentForegroundActivity();
  std::vector<DialogEntry> snapshot;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    for (const auto& e : Registry()) {
      if (owner == nullptr || e.owner == owner) {
        if (e.owner_activity != nullptr && fg != nullptr && e.owner_activity != fg) continue;
        snapshot.push_back(e);
      }
    }
  }
  size_t count = 0;
  for (auto& e : snapshot) {
    if (count >= max) break;
    out[count].content = e.content;
    out[count].dim = e.dim;
    out[count].kind = e.kind;
    out[count].token = e.token;
    bool outside_touchable = e.kind == 1;
    if (e.kind == 0 && e.dialog != nullptr) {
      const bool cancelable = FieldI(e.dialog, "mCancelable", 1) != 0;
      const bool canceled_on_touch =
          FieldI(e.dialog, "mCanceledOnTouchOutside", 1) != 0;
      outside_touchable = cancelable && canceled_on_touch;
    }
    out[count].outside_touchable = outside_touchable;
    count++;
  }
  return count;
}

bool CancelDialogByToken(VMState& state, uint32_t token) {
  if (token == 0) return false;
  VObject* dialog = nullptr;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    for (const auto& e : Registry()) {
      if (e.owner == &state && e.kind == 0 && e.token == token && e.dialog != nullptr) {
        dialog = e.dialog;
        break;
      }
    }
  }
  if (dialog == nullptr) return false;
  // 走 guest Dialog.cancel()：OnCancelListener -> dismiss() -> OnDismiss 与
  // 窗口摘除都在 guest 语义里完成，宿主只负责把外点转成这个语义事件。
  if (!CallVirtual(state, dialog, "cancel", {}, "V", nullptr, 0, nullptr)) {
    if (state.HasPendingException()) state.ClearException();
  }
  // cancel() 抛异常时也要摘掉已登记窗口，避免宿主被一个不可关闭的层卡住。
  bool removed = false;
  VObject* removed_content = nullptr;
  {
    std::lock_guard<std::mutex> lk(g_dialog_mu);
    auto& reg = Registry();
    for (auto it = reg.begin(); it != reg.end(); ++it) {
      if (it->owner == &state && it->dialog == dialog) {
        removed_content = it->content;
        reg.erase(it);
        removed = true;
        break;
      }
    }
  }
  if (removed) {
    if (removed_content != nullptr) {
      DispatchViewAttached(state, removed_content, /*attached=*/false);
    }
    nestvm::framework::WindowManagerFor(state).RemoveWindow(removed_content);
    RequestGuestLayout(state);
  }
  return true;
}

// ---- 设备验证探针（marker 文件触发；仅设备诊断，不参与 app 正常路径）----
//
// 用真实 lib 链路走一遍 Dialog.show：android.app.Dialog + Window + 内容树
// （LinearLayout/TextView builtin）→ VmLayoutHost.showDialog intrinsic →
// 窗口登记 → 快照叠加根（kPropWindowDim）→ 宿主物化。验证 show/dismiss
// 两端与 dim 遮罩，避免只能等 app 恰好走到某个弹框路径。
namespace {

void ProbeClearException(VMState& state) {
  if (state.HasPendingException()) state.ClearException();
}

void SetTextColorField(VObject* view, int32_t argb) {
  if (view == nullptr || view->klass == nullptr) return;
  VField* f = FindInstanceField(view->klass, "mTextColor");
  if (f != nullptr) SetIField(view, f->offset, argb);
}

bool ProbeCall(VMState& state, VObject* self, const char* name,
               std::vector<std::string> params, const char* ret, const Value* args, size_t n) {
  if (self == nullptr) return false;
  Value ignored{};
  if (CallVirtual(state, self, name, std::move(params), ret, args, n, &ignored)) return true;
  ProbeClearException(state);
  return false;
}

VObject* MakeProbeView(VMState& state, const char* desc, VObject* activity, bool needs_attrs) {
  bool ok = false;
  Value args[2] = {};
  args[0].ref = activity;
  args[1].ref = nullptr;
  if (needs_attrs) {
    return NewLibObject(state, desc,
                        {"Landroid/content/Context;", "Landroid/util/AttributeSet;"}, args, 2,
                        &ok);
  }
  return NewLibObject(state, desc, {"Landroid/content/Context;"}, args, 1, &ok);
}

}  // namespace

bool DebugDialogProbeShow(VMState& state, VObject* activity) {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    if (g_probe_dialog != nullptr) return false;
  }
  if (activity == nullptr || state.linker == nullptr) return false;
  VObject* dialog = MakeProbeView(state, "Landroid/app/Dialog;", activity, false);
  if (dialog == nullptr) {
    ProbeClearException(state);
    Diag("probe: dialog create failed", state.linker->last_error());
    return false;
  }
  // LinearLayout 仅注册了 (Context, AttributeSet) 构造（XML inflate 口径）。
  VObject* linear = MakeProbeView(state, "Landroid/widget/LinearLayout;", activity, true);
  if (linear == nullptr) {
    ProbeClearException(state);
    Diag("probe: linear create failed", state.linker->last_error());
    return false;
  }
  Value iv[1] = {};
  iv[0].i = 1;  // VERTICAL
  ProbeCall(state, linear, "setOrientation", {"I"}, "V", iv, 1);
  iv[0].i = 0xFFFFFFFF;  // 白底
  ProbeCall(state, linear, "setBackgroundColor", {"I"}, "V", iv, 1);
  Value pad[4] = {};
  pad[0].i = pad[1].i = pad[2].i = pad[3].i = 48;
  ProbeCall(state, linear, "setPadding", {"I", "I", "I", "I"}, "V", pad, 4);

  VObject* title = MakeProbeView(state, "Landroid/widget/TextView;", activity, false);
  VObject* body = MakeProbeView(state, "Landroid/widget/TextView;", activity, false);
  if (title == nullptr || body == nullptr) {
    ProbeClearException(state);
    Diag("probe: text create failed", state.linker->last_error());
    return false;
  }
  Value tv[1] = {};
  tv[0].ref = state.linker->AllocString(u"NestVM Dialog 窗口验证");
  ProbeCall(state, title, "setText", {"Ljava/lang/CharSequence;"}, "V", tv, 1);
  tv[0].f = 18.0f;
  ProbeCall(state, title, "setTextSize", {"F"}, "V", tv, 1);
  SetTextColorField(title, 0xFF222222);

  tv[0].ref = state.linker->AllocString(u"guest 内容树经快照导出的叠加窗口（dim 遮罩）");
  ProbeCall(state, body, "setText", {"Ljava/lang/CharSequence;"}, "V", tv, 1);
  tv[0].f = 14.0f;
  ProbeCall(state, body, "setTextSize", {"F"}, "V", tv, 1);
  SetTextColorField(body, 0xFF666666);

  Value av[1] = {};
  av[0].ref = title;
  ProbeCall(state, linear, "addView", {"Landroid/view/View;"}, "V", av, 1);
  av[0].ref = body;
  ProbeCall(state, linear, "addView", {"Landroid/view/View;"}, "V", av, 1);

  Value cv[1] = {};
  cv[0].ref = linear;
  if (!ProbeCall(state, dialog, "setContentView", {"Landroid/view/View;"}, "V", cv, 1)) {
    Diag("probe: setContentView failed", state.linker->last_error());
    return false;
  }
  // 诊断：确认 Dialog.mWindow.mContentView 的身份（应为我们创建的 linear）。
  {
    VField* wf = FindInstanceField(dialog->klass, "mWindow");
    VObject* win =
        wf != nullptr ? reinterpret_cast<VObject*>(GetRefField(dialog, wf->offset)) : nullptr;
    VField* cf =
        win != nullptr && win->klass != nullptr ? FindInstanceField(win->klass, "mContentView")
                                                : nullptr;
    VObject* wc =
        cf != nullptr ? reinterpret_cast<VObject*>(GetRefField(win, cf->offset)) : nullptr;
    Diag("probe window content class=",
        std::string(wc != nullptr && wc->klass != nullptr ? wc->klass->descriptor : "null") +
            " window=" +
            (win != nullptr && win->klass != nullptr ? win->klass->descriptor : "null") +
            " linear=" + (linear->klass != nullptr ? linear->klass->descriptor : "?"));
  }
  if (!ProbeCall(state, dialog, "show", {}, "V", nullptr, 0)) {
    Diag("probe: show failed", state.linker->last_error());
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_probe_dialog = dialog;
  }
  Diag("probe: shown", "content=" + std::to_string(reinterpret_cast<uintptr_t>(linear)));
  return true;
}

// AppCompat AlertDialog 探针：app 的真实弹框（隐私弹框 t 等）都走
// androidx.appcompat.app.h 家族；该路径经 AppCompatDelegate/AlertController
// installContent（Window.setContentView(int)）落内容树，最贴近 app 行为。
bool DebugDialogProbeShowAppCompat(VMState& state, VObject* activity) {
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    if (g_probe_dialog != nullptr) return false;
  }
  if (activity == nullptr || state.linker == nullptr) return false;
  VObject* dialog = MakeProbeView(state, "Landroidx/appcompat/app/d;", activity, false);
  if (dialog == nullptr) {
    ProbeClearException(state);
    Diag("probe appcompat: create failed", state.linker->last_error());
    return false;
  }
  Value tv[1] = {};
  tv[0].ref = state.linker->AllocString(u"AppCompat 弹框验证");
  if (!ProbeCall(state, dialog, "setTitle", {"Ljava/lang/CharSequence;"}, "V", tv, 1)) {
    Diag("probe appcompat: setTitle failed", state.linker->last_error());
  }
  tv[0].ref = state.linker->AllocString(u"AlertController installContent -> 窗口内容根");
  ProbeCall(state, dialog, "setMessage", {"Ljava/lang/CharSequence;"}, "V", tv, 1);
  ProbeClearException(state);
  if (!ProbeCall(state, dialog, "show", {}, "V", nullptr, 0)) {
    Diag("probe appcompat: show failed", state.linker->last_error());
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_probe_dialog = dialog;
  }
  Diag("probe appcompat: shown", "");
  return true;
}

void DebugDialogProbeDismiss(VMState& state) {
  VObject* dialog = nullptr;
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    dialog = g_probe_dialog;
  }
  if (dialog == nullptr) return;
  ProbeCall(state, dialog, "dismiss", {}, "V", nullptr, 0);
  ProbeClearException(state);
  {
    std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
    g_probe_dialog = nullptr;
  }
  Diag("probe: dismissed", "");
}

}  // namespace nestvm::runtime
