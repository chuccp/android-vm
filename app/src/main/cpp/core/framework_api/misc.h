#pragma once

#include "core/framework_api/common.h"

namespace dexvm::runtime {

// Context.getSystemService("connectivity"/"wifi") 落点（AOSP 服务单例语义投影）。
VObject* AllocConnectivityManager(VMState& state);
VObject* AllocWifiManager(VMState& state);
Value WindowGetDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowSetContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 资源布局膨胀面（core/framework_inflate.cc）：setContentView(int)/
// findViewById(int)/addContentView(View, LayoutParams)。
Value ActSetContentViewInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// Window.setContentView(int)（Dialog/无 owner 窗口）：返回 inflate 出的内容根。
VObject* InflateWindowContentView(VMState& state, VObject* window, uint32_t res_id, bool* ok);
// addContentView 覆盖层登记（首帧管线 traversal 后按窗口原点重排）
std::vector<VObject*> AddedContentViews(VMState& state, VObject* activity);
// 平台 LayoutInflater 单例（lib VmLayoutInflater；Context 缓存）+ 资源布局钩子
VObject* AllocPlatformLayoutInflater(VMState& state, VObject* context);
Value VmLayoutHostInflate(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok);
// 窗口类弹层（PopupMenu / PopupWindow）：lib android.widget.PopupMenu/
// PopupWindow 的 show/dismiss 钩子（实现：core/framework_view.cc +
// core/framework_dialog.cc + core/popup_bridge.cc）。
Value VmPopupShowMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupDismissMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupShowWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupDismissWindow(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
std::string GuestPathToHost(const std::string& path);
std::string HostPathToGuest(const std::string& path);
bool GuestPathAllowed(const std::string& path);
// 资源主题面（framework_resources_theme.cc）
void SetAppThemeResId(int32_t res_id);
int32_t GetAppThemeResId();
int32_t ContextOwnThemeResId(VObject* self);
Value ContextThemeWrapperInitRes(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value ContextThemeWrapperInitTheme(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value ContextThemeWrapperSetTheme(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok);
// render 管线文本度量（宿主真字体；false=桥不可用回落网格）
bool HostMeasureTextUtf16(const uint16_t* chars, int32_t len, float text_size,
                          float* out_width);
bool HostFontMetricsInt(float text_size, int32_t out[5]);
Value ErrnoExceptionInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VObject* GetContextApplicationInfo();
std::string GetContextDataDir();
std::string GetContextExternalRoot();
Value HTGetLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HTInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HTQuit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HTQuitSafely(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HTRun(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HTStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InstrCallActivityOnCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InstrCallApplicationOnCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InstrNewApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogD(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogE(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogGetStackTraceString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogI(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogV(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogW(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value MQAddIdleHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQEnqueueMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQNext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQQuit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQQuitSafely(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MQRemoveIdleHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
VObject* MakeResourcesObject(VMState& state, const std::string& apk_path, const std::string& package_name);
Value WebViewCurrentPackage(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value PILoadXmlMetaData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool PumpLooperQueues(VMState& state, std::string* error);
bool PumpQueues(VMState& state, std::string* error, bool all_loopers = false,
                size_t* dispatched_out = nullptr);
bool PumpQueuesRealtime(VMState& state, std::string* error, size_t* dispatched_out = nullptr);
void RegisterFrameworkBuiltins(ClassLinker* linker);
void RegisterProviderInfo(VMState& state, const std::string& authority, VObject* info);
Value SCElapsedRealtime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SCElapsedRealtimeNanos(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SCSleep(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SCUptimeMillis(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void SetContextApplicationInfo(VObject* app_info);
void SetContextDataDir(const std::string& dir);
void SetContextGrantedPermissions(const std::vector<std::string>& permissions);
void SetContextPermissionMaxSdk(const std::string& permission,
                                uint32_t max_sdk);
void SetContextPackageName(const std::string& package_name);
void SetContextSigningCertificate(std::string certificate);
void RegisterContextPermissionDefinition(const std::string& owner_package,
                                         const std::string& permission,
                                         const std::string& protection_level,
                                         std::string owner_certificate);
bool ContextHasPermission(const std::string& permission);
void SetContextProcessIdentity(uint32_t pid, uint32_t uid);
bool ContextPermissionAllows(const std::string& permission, uint32_t pid,
                             uint32_t uid);
void ScheduleContextPermissionRevocation(const std::string& permission);
void ApplyPendingContextPermissionRevocations();
void SetContextExternalRoot(const std::string& root);
void SetContextPackageManager(VObject* pm);
void SetContextResources(VObject* resources);
void SetResourceSeam(const ResourceSeam& seam);
Value ButtonInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value EditTextInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SwitchInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 主线程 peer 单例（builtins_thread.cc）：确定性主线程身份（framework 侧
// Looper 主绑定/身份判定用；不改 theCurrentThread 槽）。
VObject* MainThreadPeer(VMState& state);
// android.app.VmFragment：Activity-scoped FragmentManager singleton seam.
Value VmFragmentManagerForActivity(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);

// android.media 最小面（core/framework_media.cc）
Value HostGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// android.hardware 传感器桥（core/framework_sensor.cc）：
// Context.getSystemService("sensor") 落点 + android.hardware.VmSensors 钩子。
VObject* AllocSensorManager(VMState& state);
Value VmSensorsList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmSensorsPoll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 宿主通知桥（core/framework_notification.cc + core/notification_bridge.cc）：
// android.app.VmNotifications 钩子（宿主 NotificationBridge.java 下发真通知）。
Value VmNotificationsPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmNotificationsCancel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmNotificationsCancelAll(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmNotificationsCreateChannel(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value VmNotificationsDeleteChannel(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
VObject* AllocNotificationManager(VMState& state);
// lib SharedPreferencesImpl 落盘钩子（framework_content_storage.cc）：
// android.content.VmPrefsStore.{read,write}
Value VmPrefsRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPrefsWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AudioManagerGetDevices(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AudioDeviceGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MediaPlayerInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MediaPlayerNoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MediaPlayerSetPreferredDevice(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value MediaPlayerGetDuration(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MediaPlayerIsPlaying(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VideoViewSetVideoPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VideoViewSeekTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VideoViewStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VideoViewStop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VideoViewIsPlaying(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 资源布局面 widget（Switch/ProgressBar/ImageView）：字段缝 intrinsic。
Value SwitchSetChecked(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value SwitchIsChecked(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProgressBarSetProgress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProgressBarGetProgress(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ImageViewSetImageResource(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
// ---- Uri$Builder（内建内嵌类；实现在 core/framework_uri.cc）----
Value UBInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBScheme(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBEncodedAuthority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBEncodedPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBEncodedQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBEncodedFragment(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBClearQuery(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBAppendPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBAppendQueryParameter(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBToString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBBuild(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value UBBuildUpon(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// ---- View 长尾面（framework 面批量补充轮；实现在 core/framework_view.cc）----
Value LPInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPInitAttrs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPInitCopy(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPSetMargins(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPSetMarginStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPSetMarginEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPGetMarginStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LPGetMarginEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MSGetMode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MSGetSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MSMakeMeasureSpec(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 窗口焦点语义（AOSP ViewRootImpl.handleWindowFocusChanged）：
// 首帧后窗口获得焦点，Activity/View 树收到 onWindowFocusChanged(true)，
// View.hasWindowFocus() 随之变真（app 常以此为数据加载闸门）。
void SetGuestWindowFocused(VMState& state, bool focused);
bool GuestWindowFocused(VMState& state);
// View attach/窗口可见性语义（AOSP dispatchAttachedToWindow /
// onWindowVisibilityChanged）：首帧前整树分发；会话内新 addView 的子树立即分发。
void SetGuestViewAttached(VMState& state, bool attached);
bool GuestViewAttached(VMState& state);
bool DispatchViewAttached(VMState& state, VObject* view, bool attached);
// 首帧/每帧 traversal 整树派发（各 View 的 observer 单例）。
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root);
bool DispatchViewTreePreDraw(VMState& state, VObject* root);
// requestLayout/invalidate 脏位（会话帧循环据此触发 traversal）。
void RequestGuestLayout(VMState& state);
bool TakeGuestLayoutRequest(VMState& state);
bool DispatchWindowFocusChanged(VMState& state, VObject* view, bool focused);
void ClearGuestLayoutRequested(VMState& state, VObject* v);
Value TextViewAddTextWatcher(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value TextViewRemoveTextWatcher(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
extern thread_local VObject* g_context_app_info;
extern thread_local VObject* g_context_pm;
extern thread_local VObject* g_context_resources;
extern thread_local std::string g_ctx_data_dir;
extern thread_local std::string g_ctx_external_root;
extern thread_local std::map<std::string, VObject*> g_provider_registry;
extern thread_local ResourceSeam g_resource_seam;
extern thread_local std::map<std::string, VObject*> g_resources_by_apk;
extern thread_local uint64_t g_uptime_anchor_us;

}  // namespace dexvm::runtime
