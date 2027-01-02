// Guest framework 内建类（M4 阶段 1，docs 10 章 19.1-19.4 / 14 章 29.2）：
// android.content/app/os/view/widget/util 的最小可执行骨架——
// Application/Provider/Activity 生命周期面 + ActivityThread/Instrumentation
// 静态面（壳反射 mInitialApplication 等）+ TextView 构造/setText 路径。
// SharedPreferences 面已按 §31.7 B 档归位 lib（runtime-libs android.content.
// SharedPreferences* 随 runtime.dex 打包）：仅 Context.getSharedPreferences
// 薄钩子转调 lib SharedPreferencesImpl.getInstance(name)。
// 独立于 core/builtins.cc（既有宿主测试按固定源文件列表编译，不注册这些类），
// 生命周期测试经 RegisterFrameworkBuiltins 显式登记。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "apk_resources/session.h"  // XmlResEvent（resources 面字节缝）
#include "core/process_context.h"
#include "core/vm_types.h"

namespace nestvm::runtime {

class ClassLinker;
struct VMState;
struct VObject;

// 登记 framework 内建类骨架到 ClassLinker（幂等：重复调用无副作用）。
// 须在 RegisterBuiltins 之后调用（依赖 Object/String/异常类）。
void RegisterFrameworkBuiltins(ClassLinker* linker);

// Prepare the guest application class-loader object with Android-shaped
// pathList/dexElements metadata used by reflection and integrity probes.
void InitializeGuestAppClassLoader(VMState& state, VObject* loader,
                                   const std::string& apk_path,
                                   const std::string& native_lib_dir);

// Sync the VM's effective application ClassLoader with the AOSP-visible
// ContextImpl.mPackageInfo.mClassLoader field (returns the installed loader
// object when it is a VM-bound ClassLoader, otherwise nullptr).
VObject* SyncAppClassLoaderFromContext(VMState& state, VObject* context);

// Registers only VM scheduler/process seams needed when Android base classes
// are loaded from runtime-lib instead of the full framework builtin registrar.
void RegisterBridgeOnlySeams(ClassLinker* linker);
Value HostIdentityPackageName(VMState& state, VObject* self,
                              const Value* args, size_t n, bool* ok);
Value HostServicesWindowManager(VMState& state, VObject* self,
                                const Value* args, size_t n, bool* ok);
Value HostServicesAudioManager(VMState& state, VObject* self,
                               const Value* args, size_t n, bool* ok);
Value WebViewDispatchJsResult(VMState& state, VObject* self,
                              const Value* args, size_t n, bool* ok);
Value VmServiceSchedulerDispatch(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok);
void SyncHostViewId(VObject* view, int32_t id);
void SyncHostViewMeasure(VObject* view, int32_t width_spec, int32_t height_spec);
void SyncHostText(VObject* view, const std::string& text);
void SyncHostTextColor(VObject* view, int32_t color);
void SyncHostTextSize(VObject* view, float size);
void SyncHostTextStyle(VObject* view, int32_t style);
void SyncHostGravity(VObject* view, int32_t gravity);
void SyncHostPadding(VObject* view, int32_t left, int32_t top, int32_t right,
                     int32_t bottom);
std::string ResolveHostXmlViewTag(const std::string& tag);
// VmViewHost 派发包装声明已下线（类与绑定入口已删除，无调用点）。

// Projects a guest Adapter's visible item labels and selected position for the
// host Spinner bridge. Supports any adapter implementing getCount/getItem.
std::vector<std::string> ProjectGuestSpinnerItems(VMState& state, VObject* view,
                                                 int32_t* selected_position);

// boot dex 装载后的 lib 类 API 补桩第二遍（RegisterFrameworkBuiltins 首遍时
// lib 类尚未 Findable；缺方法否则在真实 app 首现即 NoSuchMethodError）。
void ApplyFrameworkApiStubs(ClassLinker* linker);

// Context 文件/存储面数据根（AOSP app data dir 语义）：设备考语境 = 宿主 app
// files 目录投影（runtime_contract 以 DirName(target_apk) 落点）；宿主测试自设
// 临时根。未显式设置时回落 NESTVM_DATA_DIR 环境变量，再回落 $TMPDIR/nestvm-ctx-data。
// VM 存储面单一（createDeviceProtectedStorageContext 等价 this 的同一口径）。
void SetContextDataDir(const std::string& dir);
std::string GetContextDataDir();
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
uint32_t GetContextProcessPid();
uint32_t GetContextProcessUid();
void SetContextApkPath(const std::string& path);
std::string GetContextApkPath();
void SetContextNativeLibDir(const std::string& dir);
std::string GetContextNativeLibDir();
void SetContextProcessIdentity(uint32_t pid, uint32_t uid);
std::string GetContextProcessNameOverride();
void SetContextProcessNameOverride(const std::string& name);
bool ContextPermissionAllows(const std::string& permission, uint32_t pid,
                             uint32_t uid);
void ScheduleContextPermissionRevocation(const std::string& permission);
void ApplyPendingContextPermissionRevocations();

// Context 服务桥系统单例（AOSP：所有 Context 同一系统 PackageManager）：
// 设备考 semface 装配后落点；宿主测试自设。getPackageManager() 未装时抛
// IllegalStateException（不伪造空服务）。ApplicationInfo 同口径。
void SetContextPackageManager(VObject* pm);
void SetContextApplicationInfo(VObject* app_info);
// XML background drawable identity used by the host renderer.
void SetViewBackgroundResource(VMState& state, VObject* view, int32_t res_id);
std::string GetViewCustomFontFile(VMState& state, VObject* view);
int32_t GetViewBackgroundResource(VMState& state, VObject* view);
void SetViewBackgroundDrawable(VMState& state, VObject* view, ObjHeader* drawable);
ObjHeader* GetViewBackgroundDrawable(VMState& state, VObject* view);
void RefreshViewDrawableState(VMState& state, VObject* view);
void SetViewBackgroundTint(VMState& state, VObject* view, int32_t color);
int32_t GetViewBackgroundTint(VMState& state, VObject* view);
void SetViewTextStyle(VMState& state, VObject* view, int32_t style);
int32_t GetViewTextStyle(VMState& state, VObject* view);
void SetViewFontFamily(VMState& state, VObject* view, const std::string& family);
std::string GetViewFontFamily(VMState& state, VObject* view);
void SetViewFocusable(VMState& state, VObject* view, bool focusable);
bool IsViewFocusable(VMState& state, VObject* view);
bool IsViewFocused(VMState& state, VObject* view);
void SetViewNextFocusId(VMState& state, VObject* view, int direction, int32_t id);
int32_t GetViewNextFocusId(VMState& state, VObject* view, int direction);
void GetViewNextFocusIds(VMState& state, VObject* view, int32_t out_ids[4]);
void SetViewFocusListener(VMState& state, VObject* view, ObjHeader* listener);
ObjHeader* GetViewFocusListener(VMState& state, VObject* view);
bool RequestViewFocus(VMState& state, VObject* view, int direction = 130,
                      ObjHeader* previously_focused_rect = nullptr);
void ClearViewFocus(VMState& state);
void SetViewScale(VMState& state, VObject* view, float x, float y);
void SetViewScaleX(VMState& state, VObject* view, float x);
void SetViewScaleY(VMState& state, VObject* view, float y);
float GetViewScaleX(VMState& state, VObject* view);
float GetViewScaleY(VMState& state, VObject* view);
void SetViewRotation(VMState& state, VObject* view, float degrees);
float GetViewRotation(VMState& state, VObject* view);
void SetViewElevation(VMState& state, VObject* view, float elevation);
float GetViewElevation(VMState& state, VObject* view);
void SetViewTranslationZ(VMState& state, VObject* view, float translationZ);
float GetViewTranslationZ(VMState& state, VObject* view);
bool IsViewSelected(VMState& state, VObject* view);
bool IsViewActivated(VMState& state, VObject* view);
bool IsViewEnabled(VMState& state, VObject* view);
void SetViewEnabled(VMState& state, VObject* view, bool enabled);
bool GetViewFitsSystemWindows(VMState& state, VObject* view);
void SetViewFitsSystemWindows(VMState& state, VObject* view, bool fits);
void SetViewOnApplyWindowInsetsListener(VMState& state, VObject* view, VObject* listener);
bool HasViewOnApplyWindowInsetsListener(VMState& state, VObject* view);
void SetViewImportantForAccessibility(VMState& state, VObject* view, int value);
int GetViewImportantForAccessibility(VMState& state, VObject* view);
void SetViewAccessibilityLiveRegion(VMState& state, VObject* view, int value);
int GetViewAccessibilityLiveRegion(VMState& state, VObject* view);
std::string GetViewContentDescriptionText(VMState& state, VObject* view);
void SetViewIncludeFontPadding(VMState& state, VObject* view, bool include);
bool GetViewIncludeFontPadding(VMState& state, VObject* view);
void SetViewLineSpacing(VMState& state, VObject* view, float extra, float multiplier);
float GetViewLineSpacingExtra(VMState& state, VObject* view);
float GetViewLineSpacingMultiplier(VMState& state, VObject* view);
void SetViewLetterSpacing(VMState& state, VObject* view, float spacing);
float GetViewLetterSpacing(VMState& state, VObject* view);
void SetViewClipChildren(VMState& state, VObject* view, bool clip);
bool GetViewClipChildren(VMState& state, VObject* view);
void SetViewClipToPadding(VMState& state, VObject* view, bool clip);
bool GetViewClipToPadding(VMState& state, VObject* view);
Value ViewSetOnClickListener(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok);
Value ViewSetOnLongClickListener(VMState& state, VObject* self, const Value* args,
                                 size_t n, bool* ok);
Value DispatchGuestViewTouch(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok);

// 外部存储根（AOSP Environment.getExternalStorageDirectory 语义源）：
// getExternalFilesDir(s)/getExternalCacheDir(s)/getExternalMediaDirs 的路径
// 基（<root>/Android/data/<pkg>/files|cache、<root>/Android/media/<pkg>，AOSP
// buildExternalStorageAppDirs 同构）。缺省 "/storage/emulated/0"（真机语义）；
// 设备考 semface 与 Environment 单例同源设置，宿主测试自设临时根。
void SetContextExternalRoot(const std::string& root);
std::string GetContextExternalRoot();
// ApplicationInfo 单例取用（AOSP ComponentInfo.applicationInfo 同源语义）：
// ProviderInfo 装配（framework/lifecycle_driver.cc）挂 applicationInfo 用。
VObject* GetContextApplicationInfo();

// ---- Resources 面（docs 20 章；首个消费方 = FileProvider meta-data）----
// 字节缝（§31.7：zip/字节解析 = VM native 缝档；apk::ReadResourceFile/
// LookupResourceId/ParseResourceXml 挂入）。未挂 = getIdentifier 0、getXml
// 抛 Resources.NotFoundException（既有测试面不变）。
struct ResourceSeam {
  bool (*open_resource_file)(const std::string& apk_path, uint32_t res_id,
                             std::string* entry_path, std::vector<uint8_t>* bytes,
                             std::string* error);
  int32_t (*lookup_resource_id)(const std::string& apk_path, const std::string& package_name,
                                const std::string& type, const std::string& entry_name);
  bool (*parse_xml_events)(const std::vector<uint8_t>& axml,
                           std::vector<apk::XmlResEvent>* out, std::string* error);
  // 值面（Resources.getString/getStringArray 语义源；未挂 = 查无语义不变）
  bool (*lookup_string)(const std::string& apk_path, uint32_t res_id, std::string* out,
                        std::string* error);
  bool (*lookup_string_array)(const std::string& apk_path, uint32_t res_id,
                              std::vector<std::string>* out, std::string* error);
  bool (*lookup_int_array)(const std::string& apk_path, uint32_t res_id,
                           std::vector<int32_t>* out, std::string* error);
  // 类型化值（Res_value 终值；LayoutInflater 面 @color/@dimen/@string 解析源）
  bool (*lookup_value)(const std::string& apk_path, uint32_t res_id, uint8_t* out_type,
                       uint32_t* out_data, std::string* out_string, std::string* error);
  // style 资源（Theme.obtainStyledAttributes 语义源；parent 链 + map 项）
  bool (*lookup_style)(const std::string& apk_path, uint32_t style_res_id, uint32_t* parent,
                       std::vector<apk::StyleItem>* items, std::string* error);
  const apk::StyleLookup* (*lookup_style_cached)(const std::string& apk_path,
                                                 uint32_t style_res_id,
                                                 std::string* error);
  // resId -> (package, type, entry) 名（getResourceName 族语义源）
  bool (*lookup_name)(const std::string& apk_path, uint32_t res_id, std::string* package,
                      std::string* type, std::string* entry, std::string* error);
  // 资产缝：assets/<name> 原始字节（AssetManager.open 语义源；查无返回 false）。
  bool (*open_asset_file)(const std::string& apk_path, const std::string& name,
                          std::vector<uint8_t>* bytes, std::string* error);
  // 资产目录列表：assets/<path>/ 直接子项（AssetManager.list 语义源）。
  bool (*list_asset_dir)(const std::string& apk_path, const std::string& path,
                         std::vector<std::string>* out, std::string* error);
  // 资产 fd 区间：assets/<name> 的 APK fd + [offset, offset+length)（AssetManager.openFd 语义源）。
  bool (*open_asset_fd)(const std::string& apk_path, const std::string& name, int* fd,
                        long long* start_offset, long long* length, std::string* error);
  // 资源 fd 缝：resId 对应 APK 内 stored entry 的 fd/offset/length
  //（Resources.openRawResourceFd 语义源）。
  bool (*open_resource_fd)(const std::string& apk_path, uint32_t res_id, int* fd,
                           long long* start_offset, long long* length, std::string* error);
  // APK 内任意 zip entry 读取缝（AssetManager.openXmlResourceParser 语义源）。
  bool (*read_apk_entry_file)(const std::string& apk_path, const std::string& entry_name,
                              std::vector<uint8_t>* bytes, std::string* error);
  // resId 命中 config 的 density（Bitmap 源密度 AOSP 语义源）。
  bool (*lookup_resource_density)(const std::string& apk_path, uint32_t res_id,
                                  int32_t* out_density, std::string* error);
};
void SetResourceSeam(const ResourceSeam& seam);
// 当前资源缝（LayoutInflater 面 @color/@dimen/@string 解析取用；可能为空表）。
const ResourceSeam* GetResourceSeam();

// Resources 实例装配（AOSP Resources(app)：一张 APK 资源表）：pm.
// getResourcesForApplication 语义落点。按 apk_path 进程内缓存单例（GC 钉住，
// 同 Context 服务桥单例口径）。
VObject* AllocResources(VMState& state, const std::string& apk_path,
                        const std::string& package_name);

// Drawable 资源面：Resources.getDrawable 返回的 drawable（含 XML vector 占位）
// 在 VM 侧登记 resource id；桥接快照对 ImageView.mDrawable 反查该 id，宿主用
// guest APK 的真实资源表装载绘制（图标/Drawable 物化的通用通路）。
// 登记时 Pin（侧表键 = GC 根），RegisterRenderPipeline 每 VM 清表。
void RegisterGuestDrawableResource(VMState& state, VObject* drawable, uint32_t res_id,
                                   bool include_state_refs);
uint32_t ResolveGuestDrawableResource(VObject* drawable);
VObject* FindGuestBitmapDrawableInGraph(VObject* root);
VObject* FindGuestBitmapInGraph(VObject* root);
void ResetGuestDrawableResources();

// Context.getResources() 单例落点（AOSP app Resources；semface/宿主测试装配）。
void SetContextResources(VObject* resources);
VObject* UpdateGuestWindowConfiguration(VMState& state, int32_t width, int32_t height);

// Activity.startActivity 请求队列（AOSP AMS 调度等价面）：存储目标组件 +
// Intent 引用（请求期 GC 钉住），LifecycleDriver 在阶段间排空并驱动目标
// Activity 生命周期（onPause/onStop 旧 -> attach/onCreate/onStart/onResume 新）。
void SetPendingActivityLaunch(const std::string& pkg, const std::string& cls, VMState& state,
                              VObject* intent, bool from_lifecycle = false,
                              int request_code = -1);
bool HasPendingActivityLaunch();
bool TakePendingActivityLaunch(std::string* pkg, std::string* cls, ObjHeader** intent,
                               bool* from_lifecycle = nullptr, int* request_code = nullptr);
void ClearPendingActivityLaunch();
// 自动拉起闭环保护：生命周期回调内自动拉起且未收到用户输入即 finish 的
// Activity 类，此后不再由生命周期回调重复拉起（用户输入驱动的显式启动不受限）。
void PushLifecycleDispatch();
void PopLifecycleDispatch();
void SetForegroundActivity(VObject* activity, bool auto_started);
VObject* CurrentForegroundActivity();
void NoteActivityFinished(VObject* activity);
void NoteUserInputForForeground();
// Activity.finish 请求队列（AOSP AMS finish 调度等价面）：LifecycleDriver 在
// 会话 tick 里暂停/停止/销毁当前 Activity 并恢复栈顶前一个。
void SetPendingActivityFinish(VMState& state, VObject* activity);
bool HasPendingActivityFinish();
VObject* TakePendingActivityFinish();
void ClearPendingActivityFinish();

// 宿主桥接值面（Host.get 语义源）：宿主推入 telephony.* 等系统服务真值快照；
// guest lib 类经 com.nestvm.runtime.Host.get(key) 读取（桥接优先）。

// app 主题资源 id（manifest <application android:theme> / launcher Activity theme
// 投影；Activity.getTheme/Context.getTheme 的 Theme 对象按此解析属性表）。
void SetAppThemeResId(int32_t res_id);
int32_t GetAppThemeResId();

// AOSP starting window 面（WindowManager 首帧前预览层）：
// - Android 12+ SplashScreen：主题 windowSplashScreenBackground / 160dp 应用图标
//   （adaptive-icon 拆成 background/foreground 两层，交宿主按系统掩码合成）；
// - 兼容旧 windowBackground 的 layer-list 背景色 + 位图兜底。
struct StartingWindowTheme {
  uint32_t color = 0xFFFFFFFFu;
  std::vector<uint8_t> bitmap;
  int32_t gravity = 0x11;
  uint32_t icon_kind = 0;  // 0=none 1=bitmap 2=adaptive(bg+fg)
  int32_t icon_size_px = 0;
  std::vector<uint8_t> icon_bitmap;
  std::vector<uint8_t> icon_background;
  std::vector<uint8_t> icon_foreground;
};

// 主题选择由调用方按 Android 口径给出（activity theme 优先、app theme 兜底）。
// app_icon_res = <application android:icon>（没有 windowSplashScreenAnimatedIcon 时兜底）。
bool ResolveStartingWindowTheme(const std::string& apk, int32_t theme_res_id,
                                int32_t app_icon_res, StartingWindowTheme* out);

// Activity 内容视图对应的窗口 decor 及其背景（窗口背景真实语义在 decor 上，
// 宿主以内容根为渲染根，需要在快照时把 decor 背景镜像到无自背景的内容根）。
VObject* ActivityWindowDecorForContentView(VMState& state, VObject* content_view);
ObjHeader* ActivityWindowBackgroundForContent(VMState& state, VObject* content_view);
// decor 背景仅以纯色 mBackgroundColor 存在时的取色（快照根背景回退）。
int32_t ActivityWindowBackgroundColorForContent(VMState& state, VObject* content_view);

// 解析主题 android:windowBackground：返回颜色或资源 id（供首帧后窗口背景绘制）。
bool ResolveWindowBackgroundTheme(const std::string& apk, int32_t theme_res_id,
                                  uint32_t* out_color, int32_t* out_resource_id);

// Guest theme color attribute (for host-materialized controls whose platform
// theme cannot inherit the guest APK's Theme).
bool ResolveThemeColorAttr(const std::string& apk, int32_t theme_res_id,
                           uint32_t attr_id, uint32_t* out_color);
// 主题属性为资源引用（例如 style=?attr/headersVerticalGridStyle）时取目标资源 id。
bool ResolveThemeReferenceAttr(const std::string& apk, int32_t theme_res_id,
                               uint32_t attr_id, uint32_t* out_res_id);
// 通用主题属性取值：解析 ?attr/... 到最终类型/数据（维度、颜色、字符串、布尔等）。
bool ResolveThemeAttrValue(const std::string& apk, int32_t theme_res_id,
                           uint32_t attr_id, uint8_t* out_type,
                           uint32_t* out_data, std::string* out_string);

// 解析主题里的布尔/整数属性（如 android:windowLightStatusBar / windowFullscreen）。
bool ResolveThemeBoolAttr(const std::string& apk, int32_t theme_res_id,
                          uint32_t attr_id, bool* out_value);
// 解析主题 defStyleAttr -> textAppearance -> bool 属性（如 Button textAllCaps）。
bool ResolveThemeStyleBoolAttr(const std::string& apk, int32_t theme_res_id,
                               uint32_t def_style_attr, uint32_t text_appearance_attr,
                               uint32_t bool_attr, bool* out_value);
// 解析主题 defStyleAttr -> textAppearance -> color 属性。
bool ResolveThemeStyleColorAttr(const std::string& apk, int32_t theme_res_id,
                                uint32_t def_style_attr, uint32_t text_appearance_attr,
                                uint32_t color_attr, uint32_t* out_color);
// 解析主题 defStyleAttr 样式链中的资源引用属性（background 等）。
bool ResolveThemeStyleResourceAttr(const std::string& apk, int32_t theme_res_id,
                                   uint32_t def_style_attr, uint32_t attr_id,
                                   uint32_t* out_res_id);

// PackageManager.resolveContentProvider 数据源（manifest ProviderEntry ->
// ProviderInfo 实例，authority 键注册表；AOSP PMS 查询面 VM 等价）。实例经
// GC 钉住（PMS 自身即根的等价语义）。重复键覆写。
void RegisterProviderInfo(VMState& state, const std::string& authority, VObject* info);
void RegisterContentProviderAuthorities(VMState& state, const std::string& authorities,
                                         VObject* provider);
void RegisterContentProviderProcessName(VMState& state, const std::string& authorities,
                                       const std::string& process_name);

// Looper/Handler/MessageQueue/Message/HandlerThread 的公开状态和生命周期由
// runtime DEX Java 持有。C++ 只保留 VmLooper 线程身份绑定、时钟和会话泵步进；
// HandlerThread.run() 通过 Looper.loop() 在自身 GuestTask 上阻塞并派发消息。
// 返回 false = 消息 dispatch 抛出 guest 异常（error 为
// "descriptor: message" 诊断，pending exception 已取走）。
bool PumpLooperQueues(VMState& state, std::string* error);
// 同上并回传本轮 dispatch 条数（会话 tick 诊断用）
bool PumpLooperQueuesCount(VMState& state, std::string* error, size_t* dispatched);
// 实时语义泵（常驻会话）：只派发已到期消息，postDelayed 按真实时间等待
bool PumpLooperQueuesRealtime(VMState& state, std::string* error, size_t* dispatched);
bool PumpLooperQueuesRealtimeBudget(VMState& state, std::string* error,
                                    size_t* dispatched, size_t max_messages,
                                    bool time_budget);
// 会话主循环在每个帧边界调用，驱动 Guest Choreographer 的帧回调。
// 返回 false = 方法调用失败（guest 异常已消费并可写入日志）；
// *has_pending 表示本帧派发后仍有待处理回调。
bool DispatchGuestChoreographerFrame(VMState& state, int64_t frame_time_nanos,
                                     bool* has_pending);
// AOSP Activity.runOnUiThread 公共落点：把 Runnable 投递到进程主 Looper。
bool PostRunnableToMainLooper(VMState& state, VObject* runnable);
// IdleHandler 执行轮数（会话诊断）
size_t IdleHandlerRuns(VMState& state);

// 全 Looper 队列排空（宿主测试专用：跨线程"虚拟时间推进"；生产路径不得用
// ——AOSP 消息只在所属线程派发，全量泵会让后台工作挤占主线程）。
bool PumpAllLooperQueues(VMState& state, std::string* error);
// 事件驱动会话循环：eventfd/epoll 唤醒（其他平台 cv），空闲阻塞等待。
void GuestEventLoopInit();
void GuestEventLoopClose();
void GuestEventLoopWake();
int GuestEventLoopWaitMs(int timeout_ms);
// 当前线程 Looper 队头消息距到期的毫秒数（<=0 表示已到期）；无消息返回 -1。
int64_t NextLooperMessageDelayMs(VMState& state, bool* has_message);

// AOSP View.resolveLayoutParams 等价面：LP 的 START/END 锚点按布局方向落
// resolved* 槽（ConstraintLayout.LayoutParams 覆写 resolveLayoutDirection；
// inflater/addView 直写 mLayoutParams 的路径必须补此调用）。direction=0 即 LTR。
void ResolveLayoutParamsDirection(VMState& state, ObjHeader* lp, int32_t direction);

}  // namespace nestvm::runtime
