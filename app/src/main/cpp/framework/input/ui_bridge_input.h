// 点击回灌缝（P1 最小面）：host 点击 -> viewId -> guest listener 注入/派发。
// 契约面（docs 设计："监听器派发归桥接层"）：
//   host 点击（宿主物化器 onClick）-> viewId -> InjectGuestClick -> guest
//   View.performClick 缝 -> setOnClickListener 登记的 guest listener.onClick。
// 实现体在 framework/intrinsics/framework_view.cc（缝接 TU）：登记表持有 guest View/listener
// 指针，随 VM 会话存活——只允许在活会话（调用方持 VMState）里触达 guest 堆；
// vm_state == nullptr 为设备侧会话外探测（只回通路状态，零 guest 堆访问）。
#pragma once

#include <cstdint>
#include <string>

namespace nestvm::runtime {
struct VMState;
struct VObject;
}  // namespace nestvm::runtime

namespace nestvm::session {
struct TouchEvent;
struct GuestKeyEvent;
struct GenericMotionEvent;
}

namespace nestvm::bridge {

// host 点击回灌通路：viewId -> 登记的 guest listener -> onClick(View) 派发。
// 返回状态串（宿主 logcat/报告消费）：
//   "dispatched viewId=N listener=1"       —— listener.onClick 已执行
//   "dispatched viewId=N listener=0"       —— 会话内已知 view 但无监听器
//   "no-view viewId=N"                     —— 会话内无匹配 viewId
//   "channel-ok viewId=N guest-session=absent" —— 会话外（设备侧安全形态）
std::string InjectGuestClick(nestvm::runtime::VMState* vm_state, int32_t view_id);

// 按快照 handle.object_id 寻址的点击回灌（推荐路径）。guest View 身份稳定，
// 对 mId==0 的视图（列表容器/自绘行等）不会像 viewId 通道那样退化成
// "第一条 mId==0 记录"，避免派发到已回收的旧监听器。状态串同 viewId 通道：
//   "dispatched objectId=N listener=1/0" / "no-view objectId=N" / channel-ok …
std::string InjectGuestObjectClick(nestvm::runtime::VMState* vm_state, uint32_t object_id);

// Dispatches the guest activation semantics for a concrete View. Used by the
// session touch path when a host-backed widget consumes DOWN but its reflected
// dispatchTouchEvent does not consume UP.
std::string DispatchGuestClickForView(nestvm::runtime::VMState* vm_state,
                                      nestvm::runtime::VObject* view);

// 宿主原生焦点变化 -> guest View.requestFocus()/clearFocus()。方向键由宿主
// 真 View 焦点系统完成空间导航，guest 必须同步焦点身份才能更新自定义焦点皮肤、
// onFocusChange 与 Activity.currentFocus。
std::string InjectGuestObjectFocus(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                   bool focused);

// AdapterView 行点击：host position/id -> guest OnItemClickListener；没有 item
// listener 时回落到该 AdapterView 自身的点击语义（兼容现有 View 点击路径）。
std::string InjectGuestObjectAdapterClick(nestvm::runtime::VMState* vm_state,
                                         uint32_t object_id, int32_t position,
                                         int64_t row_id);

// AdapterView selection：host Spinner 下拉选中 -> guest setSelection/OnItemSelected.
std::string InjectGuestObjectAdapterSelection(nestvm::runtime::VMState* vm_state,
                                             uint32_t object_id, int32_t position);

// 长按回灌：objectId -> guest View.performLongClick()（派发登记的
// OnLongClickListener.onLongClick(View)）。状态串：
//   "dispatched objectId=N long=1/0" / "no-view objectId=N" / channel-ok …
std::string InjectGuestObjectLongClick(nestvm::runtime::VMState* vm_state, uint32_t object_id);

// 文本输入回灌：objectId -> guest setText(CharSequence) + TextWatcher 通知
// （宿主 EditText 键入 -> guest 文本/监听器）。状态串：
//   "dispatched objectId=N text-len=M" / "no-view objectId=N" / channel-ok …
std::string InjectGuestObjectText(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                  const std::string& text);
std::string InjectGuestObjectSelection(nestvm::runtime::VMState* vm_state,
                                       uint32_t object_id, int32_t start, int32_t end);
std::string InjectGuestObjectImeAction(nestvm::runtime::VMState* vm_state,
                                       uint32_t object_id, int32_t action_id);

// Raw pointer transport. Hit-testing starts at the Guest content root, resolves
// the deepest child in Guest layout coordinates and bubbles an unhandled event
// through Guest parents. The stored down target receives MOVE/UP/CANCEL.
std::string DispatchGuestTouchEvent(nestvm::runtime::VMState* vm_state,
                                    nestvm::runtime::VObject* content,
                                    const nestvm::session::TouchEvent& event);
void StoreGuestOverscroll(nestvm::runtime::VMState& state,
                          nestvm::runtime::VObject* view, int32_t x, int32_t y);
bool TakeGuestOverscroll(uint32_t* object_id, int32_t* x, int32_t* y);
void RegisterExternalNativeWindow(uint32_t guest_surface_id, void* native_window);
void UnregisterExternalNativeWindow(uint32_t guest_surface_id);
void* FindExternalNativeWindow(uint32_t guest_surface_id);
void* WaitExternalNativeWindow(uint32_t guest_surface_id, int timeout_ms);
bool AdvanceGuestFlings(nestvm::runtime::VMState* vm_state, int64_t elapsed_ms);
std::string DispatchGuestKeyEvent(nestvm::runtime::VMState* vm_state,
                                  nestvm::runtime::VObject* content,
                                  const nestvm::session::GuestKeyEvent& event);
std::string DispatchGuestGenericMotion(
    nestvm::runtime::VMState* vm_state, nestvm::runtime::VObject* content,
    const nestvm::session::GenericMotionEvent& event);
uint32_t GuestObjectIdForView(nestvm::runtime::VMState& state,
                              nestvm::runtime::VObject* view);
uint32_t GuestStableObjectId(nestvm::runtime::VMState& state,
                             nestvm::runtime::VObject* object);
nestvm::runtime::VObject* FindGuestViewByObjectId(nestvm::runtime::VMState& state,
                                                 uint32_t object_id);

// 宿主 WebView 内核生命周期回调 -> guest WebView.dispatchHostWebViewEvent
// （通知 guest WebViewClient/WebChromeClient）。type 见 session_state.h。
std::string InjectGuestWebViewEvent(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                    int32_t type, const std::string& url,
                                    const std::string& extra, const std::string& extra2,
                                    int32_t progress);

// SeekBar 拖动回灌（phase：0 progress / 1 startTracking / 2 stopTracking）：
// objectId -> guest SeekBar.onHostProgressChanged/onHostStartTrackingTouch/
// onHostStopTrackingTouch（lib SeekBar 的 AOSP 监听器语义）。状态串：
//   "dispatched objectId=N seek-phase=P value=V" / "no-view …" / channel-ok …
std::string InjectGuestObjectSeek(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                  int32_t progress, int32_t phase);

// RatingBar 拖星回灌：objectId + milliRating -> guest onHostRatingChanged
// （fromUser=true 的 OnRatingBarChangeListener 语义）。状态串：
//   "dispatched objectId=N rating-milli=V" / "no-view …" / channel-ok …
std::string InjectGuestObjectRating(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                    int32_t milli_rating);

// Scrollable 宿主本地 viewport -> guest View.scrollTo(x,y) 回灌。
// 状态串："dispatched objectId=N scroll=X,Y" / "no-view …" / channel-ok …
std::string InjectGuestObjectScroll(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                    int32_t x, int32_t y);

// DrawerLayout 开合回灌：objectId + open -> guest onHostDrawerStateChanged
// （lib DrawerLayout 按新状态通知 DrawerListener）。状态串：
//   "dispatched objectId=N drawer-open=1/0" / "no-view …" / channel-ok …
std::string InjectGuestObjectDrawer(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                    bool open);

// Toolbar 菜单项点击回灌：objectId + index -> guest onHostMenuItemClick
// （lib Toolbar 派发 OnMenuItemClickListener）。状态串：
//   "dispatched objectId=N menu-index=I" / "no-view …" / channel-ok …
std::string InjectGuestObjectMenuClick(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                       int32_t index);

// 选择器字段回灌：objectId + (a,b,c) -> guest onHostFieldsChanged（DatePicker
// 年月日 / TimePicker 时分；lib 控件覆写该方法派发 OnDate/OnTimeChangedListener）。
// 状态串："dispatched objectId=N fields=a,b,c" / "no-view …" / channel-ok …
std::string InjectGuestObjectFields(nestvm::runtime::VMState* vm_state, uint32_t object_id,
                                    int32_t a, int32_t b, int32_t c);

// 窗口类弹层回灌：token + kind -> guest 弹层对象（PopupWindow/Dialog；
//   PopupMenu 使用独立宿主弹出通道）。
//   kind=0 菜单项点击：onHostMenuItemClick(index)（lib PopupMenu 派发
//          OnMenuItemClickListener 并关闭）；
//   kind=1 宿主外点关闭：PopupWindow 走 onHostDismissed()+摘除叠加根；
//          Dialog 走 guest Dialog.cancel()（OnCancel/OnDismiss + 摘除窗口）。
// 状态串："dispatched token=N menu-index=I" / "dispatched token=N dismissed" /
//         "no-popup token=N" / channel-ok …
std::string InjectGuestObjectPopup(nestvm::runtime::VMState* vm_state, uint32_t token,
                                   int32_t kind, int32_t index);

// 该 guest View 是否登记了 long-click 监听器（快照 kPropHasLongClickListener 用）。
bool HasGuestLongClickListener(nestvm::runtime::VMState& state,
                               nestvm::runtime::VObject* view);

// 当前登记的 guest 监听器个数（会话内断言用）。
size_t GuestClickListenerCount(nestvm::runtime::VMState& state);

// 该 guest View 是否登记了监听器（快照 kPropHasClickListener 用；无副作用）。
bool HasGuestClickListener(nestvm::runtime::VMState& state,
                           nestvm::runtime::VObject* view);

// 视图登记（快照导出 walk 时调用：object_id -> view 映射，点击回灌查路）。
void NoteGuestView(nestvm::runtime::VMState& state, nestvm::runtime::VObject* view,
                   uint32_t object_id);

// 快照 walk 边界（BuildSnapshotFromGuest 首尾调用）：推进/淘汰登记表代号，
// 只让当前树内视图参与点击派发与 listener GC 根。
void BeginGuestSnapshotWalk(nestvm::runtime::VMState& state);
void EndGuestSnapshotWalk(nestvm::runtime::VMState& state);

// 登记表（监听器 + 视图映射）清空（RegisterRenderPipeline 每 VM 引导调用；
// 防跨会话悬挂）。
void ClearGuestClickListeners(nestvm::runtime::VMState& state);

}  // namespace nestvm::bridge
