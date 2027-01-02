#pragma once

#include <mutex>

#include "framework/intrinsics/framework_api/common.h"
#include "core/process_context.h"
#include "framework/intrinsics/framework_session.h"

namespace nestvm::runtime {

// Context.getSystemService("connectivity"/"wifi") 落点（AOSP 服务单例语义投影）。
VObject* AllocConnectivityManager(VMState& state);
VObject* AllocWifiManager(VMState& state);
Value WindowGetDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowSetContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowPeekDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// AOSP Activity/Window 内容根解析：Activity 未显式 setContentView 但内容被
// FragmentManager 等直接挂到窗口 android.R.id.content 容器时，以该容器作为
// 桥接出画的内容根（并缓存回 mContentView）。
VObject* ResolveActivityContentView(VMState& state, VObject* activity);
// allow_empty=true 时：Activity 未调用 setContentView 且窗口内容容器为空，也返回
// 该容器作为可渲染内容根（空窗口仍有 Decor/ActionBar 与窗口背景）。
VObject* ResolveActivityWindowContent(VMState& state, VObject* activity, bool allow_empty);
// 资源布局膨胀面（framework/intrinsics/framework_inflate.cc）：setContentView(int)/
// findViewById(int)/addContentView(View, LayoutParams)。
Value ActSetContentViewInt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool ResolveGuestStringResource(
    VMState& state, VObject* context, int32_t resource_id,
    std::string* out);
// C14：Context/Resources 窄 facade 的两个解析面（guest 资源表，不经宿主）。
bool ResolveGuestDimensionResource(
    VMState& state, VObject* context, int32_t resource_id, float* out);
bool ResolveGuestThemeColorAttribute(
    VMState& state, VObject* context, uint32_t attr_id, int32_t* out);
bool ResolveGuestThemeBoolAttribute(
    VMState& state, VObject* context, uint32_t attr_id, bool* out);
bool ResolveGuestDrawablePadding(
    VMState& state, VObject* context, int32_t resource_id, int32_t out[4]);
bool ResolveGuestThemeStyleBoolAttribute(
    VMState& state, VObject* context, uint32_t def_style_attr,
    uint32_t text_appearance_attr, uint32_t bool_attr, bool* out);
bool ResolveGuestThemeStyleColorAttribute(
    VMState& state, VObject* context, uint32_t def_style_attr,
    uint32_t text_appearance_attr, uint32_t color_attr, int32_t* out);
bool ResolveGuestThemeStyleResourceAttribute(
    VMState& state, VObject* context, uint32_t def_style_attr,
    uint32_t attr_id, int32_t* out);
// Window.setContentView(int)（Dialog/无 owner 窗口）：返回 inflate 出的内容根。
VObject* InflateWindowContentView(VMState& state, VObject* window, uint32_t res_id, bool* ok);
// addContentView 覆盖层登记（首帧管线 traversal 后按窗口原点重排）
std::vector<VObject*> AddedContentViews(VMState& state, VObject* activity);
// 平台 LayoutInflater 单例（lib VmLayoutInflater；Context 缓存）+ 资源布局钩子
VObject* AllocPlatformLayoutInflater(VMState& state, VObject* context);
Value VmLayoutHostInflate(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok);
// 窗口类弹层（PopupMenu / PopupWindow）：lib android.widget.PopupMenu/
// PopupWindow 的 show/dismiss 钩子（实现：framework/intrinsics/framework_view.cc +
// framework/intrinsics/framework_dialog.cc + hostbridge/popup_bridge.cc）。
Value VmPopupShowMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupDismissMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupShowWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPopupDismissWindow(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
std::string VmPathToHost(const std::string& path);
std::string HostPathToGuest(const std::string& path);
bool VmPathAllowed(const std::string& path);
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
Value InstrCallActivityOnCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InstrCallApplicationOnCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value InstrNewApplication(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogD(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogE(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogGetStackTraceString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogIsLoggable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogWThrowable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LogI(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
Value LogPrintln(VMState& s, VObject* o, const Value* a, size_t n, bool* ok);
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
Value PMGetXml(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value PMGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
bool PumpLooperQueues(VMState& state, std::string* error);
bool PumpQueues(VMState& state, std::string* error, bool all_loopers = false,
                size_t* dispatched_out = nullptr);
bool PumpQueuesRealtime(VMState& state, std::string* error, size_t* dispatched_out = nullptr);
bool PumpQueuesRealtimeBudget(VMState& state, std::string* error,
                              size_t* dispatched_out, size_t max_messages,
                              bool time_budget);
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
std::string GetContextPackageName();
const std::string& CtxPackageNameRef();
uint32_t GetContextProcessPid();
uint32_t GetContextProcessUid();
void SetContextApkPath(const std::string& path);
std::string GetContextApkPath();
void SetContextNativeLibDir(const std::string& dir);
std::string GetContextNativeLibDir();
void SetContextProcessIdentity(uint32_t pid, uint32_t uid);
bool ContextPermissionAllows(const std::string& permission, uint32_t pid,
                             uint32_t uid);
void ScheduleContextPermissionRevocation(const std::string& permission);
void ApplyPendingContextPermissionRevocations();
void SetContextExternalRoot(const std::string& root);
void SetContextPackageManager(VObject* pm);
void SetContextResources(VObject* resources);
void SetResourceSeam(const ResourceSeam& seam);
// 主线程 peer 单例（builtins_thread.cc）：确定性主线程身份（framework 侧
// Looper 主绑定/身份判定用；不改 theCurrentThread 槽）。
VObject* MainThreadPeer(VMState& state);
// android.app.VmFragment：Activity-scoped FragmentManager singleton seam.
Value VmFragmentManagerForActivity(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);

// android.media 最小面（framework/intrinsics/framework_media.cc）
Value HostGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// android.hardware 传感器桥（framework/intrinsics/framework_sensor.cc）：
// Context.getSystemService("sensor") 落点 + android.hardware.VmHostSensors 钩子。
VObject* AllocSensorManager(VMState& state);
Value VmHostFeaturesHas(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// android.hardware.VmHostAudio：AudioTrack -> 宿主 AAudio 输出桥。
Value VmHostAudioOpen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioPlay(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioPause(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioStop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioFlush(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioRelease(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostAudioSetVolume(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostSensorsList(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostSensorsPoll(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 宿主通知桥（framework/intrinsics/framework_notification.cc + hostbridge/notification_bridge.cc）：
// android.app.VmHostNotifications 钩子（宿主 NotificationBridge.java 下发真通知）。
Value VmHostNotificationsPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostNotificationsCancel(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostNotificationsCancelAll(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmHostNotificationsCreateChannel(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value VmHostNotificationsDeleteChannel(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
VObject* AllocNotificationManager(VMState& state);
// lib SharedPreferencesImpl 落盘钩子（framework_content_storage.cc）：
// android.content.VmPrefsStore.{read,write}
Value VmPrefsRead(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPrefsWrite(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPrefsDecodeV2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJsonScanClean(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJsonScanString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJsonScanTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmJsonUnescapeString(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmRegexMatch(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmRegexReplace(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPrefsDecodeV1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmPrefsEncodeV2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AudioManagerGetDevices(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value AudioDeviceGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MediaCodecCreateByCodecName(VMState& state, VObject* self, const Value* args,
                                  size_t n, bool* ok);
Value MediaCodecConfigure(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok);
Value MediaCodecStart(VMState& state, VObject* self, const Value* args, size_t n,
                      bool* ok);
Value MediaCodecStop(VMState& state, VObject* self, const Value* args, size_t n,
                     bool* ok);
Value MediaCodecFlush(VMState& state, VObject* self, const Value* args, size_t n,
                      bool* ok);
Value MediaCodecRelease(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok);
Value MediaCodecDequeueInputBuffer(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok);
Value MediaCodecGetInputBuffers(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok);
Value MediaCodecGetInputBuffer(VMState& state, VObject* self, const Value* args,
                               size_t n, bool* ok);
Value MediaCodecQueueInputBuffer(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok);
Value MediaCodecQueueSecureInputBuffer(VMState& state, VObject* self, const Value* args,
                                       size_t n, bool* ok);
Value MediaCodecDequeueOutputBuffer(VMState& state, VObject* self, const Value* args,
                                    size_t n, bool* ok);
Value MediaCodecGetOutputBuffer(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok);
Value MediaCodecReleaseOutputBufferBool(VMState& state, VObject* self, const Value* args,
                                        size_t n, bool* ok);
Value MediaCodecReleaseOutputBufferTime(VMState& state, VObject* self, const Value* args,
                                        size_t n, bool* ok);
Value MediaCodecSetOutputSurface(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok);
Value MediaCodecGetOutputFormat(VMState& state, VObject* self, const Value* args,
                                size_t n, bool* ok);
Value MediaCodecSetVideoScalingMode(VMState& state, VObject* self, const Value* args,
                                    size_t n, bool* ok);
Value MediaCodecNoOp(VMState& state, VObject* self, const Value* args, size_t n,
                     bool* ok);
Value MediaCodecGetName(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok);
Value MediaCodecSetCallback(VMState& state, VObject* self, const Value* args,
                            size_t n, bool* ok);
Value VmHostCodecEventRun(VMState& state, VObject* self, const Value* args,
                          size_t n, bool* ok);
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
// ---- Uri$Builder（内建内嵌类；实现在 framework/intrinsics/framework_uri.cc）----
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
// ---- View 长尾面（framework 面批量补充轮；实现在 framework/intrinsics/framework_view.cc）----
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
bool GuestLayoutRequestPending(VMState& state);
void RequestGuestDraw(VMState& state);
bool TakeGuestDrawRequest(VMState& state);
bool GuestDrawRequestPending(VMState& state);
bool DispatchWindowFocusChanged(VMState& state, VObject* view, bool focused);
void ClearGuestLayoutRequested(VMState& state, VObject* v);
bool IsGuestLayoutRequested(VMState& state, VObject* v);
bool TakeGuestLayoutRequestedView(VMState& state, VObject* v);
// =====================================================================
// 会话级 framework 上下文（多 AppProcess 常驻：按 VMState 隔离，见
// framework/intrinsics/framework_session.h）。以下标识符保留原名，宏展开到当前会话的字段，
// 避免改动大量调用点；ResourceSeam 是进程级静态函数表，保持全局一份。
// =====================================================================
#define g_ctx_state_mutex (::nestvm::runtime::ProcessCurrentSession().ctx_state_mutex)
#define g_ctx_granted_permissions (::nestvm::runtime::ProcessCurrentSession().ctx_granted_permissions)
#define g_ctx_pending_permission_revocations (::nestvm::runtime::ProcessCurrentSession().ctx_pending_permission_revocations)
#define g_ctx_permission_max_sdk (::nestvm::runtime::ProcessCurrentSession().ctx_permission_max_sdk)
#define g_ctx_package_name (::nestvm::runtime::ProcessCurrentSession().ctx_package_name)
#define g_ctx_package_name_ready (::nestvm::runtime::ProcessCurrentSession().ctx_package_name_ready)
#define g_ctx_signing_certificate (::nestvm::runtime::ProcessCurrentSession().ctx_signing_certificate)
#define g_ctx_permission_definitions_mutex (::nestvm::runtime::ProcessCurrentSession().ctx_permission_definitions_mutex)
#define g_ctx_permission_definitions (::nestvm::runtime::ProcessCurrentSession().ctx_permission_definitions)
#define g_ctx_process_pid (::nestvm::runtime::ProcessCurrentSession().ctx_process_pid)
#define g_ctx_process_uid (::nestvm::runtime::ProcessCurrentSession().ctx_process_uid)
#define g_ctx_process_name_override (::nestvm::runtime::ProcessCurrentSession().ctx_process_name_override)
#define g_ctx_apk_path (::nestvm::runtime::ProcessCurrentSession().ctx_apk_path)
#define g_ctx_native_lib_dir (::nestvm::runtime::ProcessCurrentSession().ctx_native_lib_dir)
#define g_ctx_data_dir (::nestvm::runtime::ProcessCurrentSession().ctx_data_dir)
#define g_ctx_data_dir_ready (::nestvm::runtime::ProcessCurrentSession().ctx_data_dir_ready)
#define g_ctx_external_root (::nestvm::runtime::ProcessCurrentSession().ctx_external_root)
#define g_context_pm (::nestvm::runtime::ProcessCurrentSession().context_pm)
#define g_context_app_info (::nestvm::runtime::ProcessCurrentSession().context_app_info)
#define g_context_resources (::nestvm::runtime::FrameworkCurrentSession().context_resources)
#define g_context_assets (::nestvm::runtime::FrameworkCurrentSession().context_assets)
#define g_resources_by_apk (::nestvm::runtime::FrameworkCurrentSession().resources_by_apk)
#define g_provider_registry (::nestvm::runtime::FrameworkCurrentSession().provider_registry)
#define g_app_theme_res_id (::nestvm::runtime::FrameworkCurrentSession().app_theme_res_id)
#define g_drawable_res_mu (::nestvm::runtime::FrameworkCurrentSession().drawable_res_mu)
#define g_drawable_res (::nestvm::runtime::FrameworkCurrentSession().drawable_res)
#define g_uptime_anchor_us (::nestvm::runtime::FrameworkCurrentSession().uptime_anchor_us)

extern ResourceSeam g_resource_seam;

}  // namespace nestvm::runtime
