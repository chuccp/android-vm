// VM 侧 Framework 生命周期驱动器（M4 阶段 1，docs 10 章 19.2/19.3、
// 11 章 S5/S6）：按 AOSP 可观察顺序驱动
//   Application 实例化 -> attachBaseContext -> install Providers（desc initOrder，
//   逐个 attachInfo+onCreate）-> Application.onCreate -> launcher Activity 实例化
//   -> attach -> onCreate -> onStart -> onResume -> onPostResume。
// 每步可插观测（phase 名/耗时），失败即停并带原因（S5：Guest 异常记录后终止）。
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/interpreter.h"
#include "apk_resources/session.h"

namespace nestvm::framework {

// 一个 manifest 组件（provider 等）
struct ProviderSpec {
  std::string class_name;  // dot 名或 descriptor
  int32_t init_order = 0;
  apk::ProviderEntry entry;  // manifest 值投影源（缺省 = 无 manifest 条目）
};

struct LifecycleConfig {
  std::string package_name;
  std::string application_class;  // 空 = android.app.Application（AOSP 默认）
  std::string app_component_factory;  // 空 = android.app.AppComponentFactory
  std::vector<ProviderSpec> providers;
  std::string activity_class;  // 空 = 跳过 Activity 阶段
  std::string launcher_category = "android.intent.category.LAUNCHER";
  // manifest android:launchMode（已展开的全限定类名 -> 0..3；AOSP 语义）
  std::unordered_map<std::string, int> activity_launch_modes;
  // manifest 主题（AOSP ActivityInfo.theme / ApplicationInfo.theme）：
  // 按 Activity 类名解析失败时回落到应用主题。
  std::unordered_map<std::string, int32_t> activity_themes;
  int32_t application_theme = 0;
  // 桌面快捷方式冷启动覆盖：非空时替换默认 MAIN/LAUNCHER Intent。
  std::string launch_action;
  std::string launch_data;
  std::string launch_target_package;
  std::string launch_target_class;
};

// 从 ManifestInfo 生成配置（相对名按包名展开；providers 按 initOrder 降序）。
LifecycleConfig ConfigFromManifest(const apk::ManifestInfo& manifest);

// ---- manifest 值投影装配（AOSP PackageParser/PackageItemInfo 同型语义）----
// <meta-data> 投影 -> android.os.Bundle（typed value 分型 put：string/int/bool/
// float/resource->int；AOSP parseMetaData 同口径）。空清单 / 无 Bundle 类 /
// 构造失败 -> nullptr（AOSP：无 <meta-data> = metaData null）。
// error（可选）给出可归因的失败原因（类缺失 / 分配失败 / 某个 key 的 put 失败）。
nestvm::runtime::VObject* AssembleMetaBundle(nestvm::runtime::VMState& state,
                                           const std::vector<apk::MetaEntry>& metas,
                                           std::string* error = nullptr);

// PackageInfo.versionCode/versionName = manifest 真值（字段按名定位；
// semface（contract/host_jni/runtime_contract.cpp）与宿主测试共用同一投影）。
void ProjectPackageInfo(nestvm::runtime::VMState& state, nestvm::runtime::VObject* package_info,
                        const apk::ManifestInfo& manifest);

// manifest ProviderEntry -> ProviderInfo 实例（AOSP ProviderInfo 公开字段面全
// 装配：相对名已展开的 name 由调用方给；authority 原串保留；applicationInfo =
// Context 服务桥单例；metaData = AssembleMetaBundle）。BuildProviderInfo 与
// resolveContentProvider 注册表（RegisterProviderInfo）共用本装配。
nestvm::runtime::VObject* AssembleProviderInfo(nestvm::runtime::VMState& state,
                                              const std::string& package_name,
                                              const apk::ProviderEntry& entry,
                                              nestvm::runtime::VObject** out,
                                              std::string* error = nullptr);

// Resources 面字节缝挂载（session arsc/zip/AXML -> framework_builtins 钩子；
// 幂等；LifecycleDriver::Run 入口自挂，设备/宿主测试零额外接线）。
void InstallResourceSeam();

struct PhaseRecord {
  std::string name;
  int64_t elapsed_ms = 0;
  int64_t elapsed_us = 0;  // 微秒级耗时，供 perf_snapshot / 细粒度归因使用
  bool ok = false;
  std::string error;  // 失败原因（含 guest 异常类与消息）
};

// 观测钩子：每阶段 begin/end 各一次（end 时 record 已填）。
using PhaseObserver =
    std::function<void(const std::string& phase, bool begin, const PhaseRecord* record)>;

// 单阶段执行器（与 Run 内部 phase 一致：观测 + 计时 + PhaseRecord 落盘；
// 首帧管线用它把 19.6 子阶段并入同一 phase 序列）。
using PhaseRunner = std::function<bool(const std::string& name,
                                       const std::function<bool(std::string*)>& fn)>;

// 首帧管线钩子（M4.2，docs 10 章 19.6）：Run() 在 launcher Activity RESUMED
// （onPostResume）后调用，按 addView→traversal→submit→present→mark first
// frame 补跑（activity.onCreate 的 setContentView 已存 mContentView）。
// 实现落点 framework/render.cc RunFirstFramePipeline；未设置钩子时不产生
// 任何额外 phase（M4.1 13 phase 行为不变）。
using FirstFramePresenter = std::function<bool(nestvm::runtime::VObject* activity,
                                          const PhaseRunner& run_phase, std::string* error)>;

class LifecycleDriver {
 public:
  LifecycleDriver(nestvm::runtime::VMState& state, nestvm::runtime::VObject* app_class_loader);

  void set_observer(PhaseObserver observer) { observer_ = std::move(observer); }
  void set_first_frame_presenter(FirstFramePresenter presenter) {
    first_frame_presenter_ = std::move(presenter);
  }
  // ProviderInfo 注册诊断实时汇（进度日志消费；nullptr = 只留存报告列表）
  void set_diagnostic_sink(std::function<void(const std::string&)> sink) {
    diagnostic_sink_ = std::move(sink);
  }

  // 跑完整生命周期链；失败即停。成功 true。
  bool Run(const LifecycleConfig& config);
  bool RunOnCurrentGuestThread(const LifecycleConfig& config);
  // 处理会话中 startActivity / finish 排队的请求，并切到目标 Activity 的首帧。
  // 返回是否实际发生了 Activity 切换。
  bool ResumePendingActivities();
  // 新 Activity 首帧已入宿主帧队列后调用：补跑被延后的旧 Activity onStop /
  // onDestroy。AOSP 在 Android 10+ 把旧 Activity 的 onStop 延后到新 Activity
  // 已 RESUMED 且首帧可见之后；这样旧页面收尾（释放播放器、加载 native 库等，
  // 实测可达 0.5-0.9s）不再拖住新页面第一帧显示。
  bool HasDeferredActivityRetire() const { return !pending_retire_.empty(); }
  void RunDeferredActivityRetire();

  const std::vector<PhaseRecord>& phases() const { return phases_; }
  const std::string& error() const { return error_; }
  bool ok() const { return ok_; }
  // ProviderInfo 预装配/注册诊断（authority 注册 ok/failed 逐条；exam 报告消费）
  const std::vector<std::string>& provider_registration() const { return provider_registration_; }

  nestvm::runtime::VObject* application() const { return application_; }
  nestvm::runtime::VObject* activity() const { return activity_; }
  nestvm::runtime::VObject* activity_thread() const { return activity_thread_; }
  nestvm::runtime::VObject* base_context() const { return base_context_; }

 private:
  bool Fail(const std::string& reason);  // 失败原因（phase 前缀由 Run 统一加）
  // 主线程 onPostResume 之后内容视图可能尚未 setContentView：按真实 Looper
  // 语义持续 pump 主线程到期消息，并处理期间 startActivity 的切换，直到
  // 当前 Activity 内容视图就绪或超时。
  bool WaitForActivityContent(int timeout_ms);
  // guest 异常 -> "descriptor: message"（detailMessage），并清 pending。
  std::string TakeExceptionDiagnosis();
  bool CallVirtualOn(nestvm::runtime::VObject* obj, const char* name,
                     std::vector<std::string> params, const char* ret,
                     const nestvm::runtime::Value* args, size_t n,
                     nestvm::runtime::Value* out);
  // AOSP ActivityThread.getInstrumentation()：Instrumentation 可被应用侧
  // 替换（hook/delegate），每次生命周期调用都读 ActivityThread.mInstrumentation。
  nestvm::runtime::VObject* CurrentInstrumentation();
  bool CallInstrumentation(const char* name, std::vector<std::string> params,
                           const nestvm::runtime::Value* args, size_t n);
  bool Instantiate(const std::string& class_name, nestvm::runtime::VObject** out);
  bool InstantiateAppComponentFactory(nestvm::runtime::VObject* app_info);
  bool InstantiateComponent(const char* kind, const std::string& class_name,
                            nestvm::runtime::VObject** out);
  bool LaunchActivity(const std::string& class_name, nestvm::runtime::ObjHeader* intent,
                      nestvm::runtime::VObject** out, bool auto_launched = false,
                      int request_code = -1);
  // manifest ProviderEntry -> 真实 ProviderInfo 实例（AOSP ProviderInfo 公开
  // 字段面全装配；见 BuildProviderInfo 实现注释）。
  bool BuildProviderInfo(const LifecycleConfig& config, const ProviderSpec& spec,
                         nestvm::runtime::VObject** out);

  nestvm::runtime::VMState& state_;
  nestvm::runtime::VObject* app_loader_ = nullptr;
  nestvm::runtime::VObject* app_component_factory_ = nullptr;
  std::string app_component_factory_name_;
  PhaseObserver observer_;
  FirstFramePresenter first_frame_presenter_;
  std::function<void(const std::string&)> diagnostic_sink_;
  void RecordProviderRegistration(const std::string& line);
  std::vector<PhaseRecord> phases_;
  std::vector<std::string> provider_registration_;
  std::string error_;
  bool ok_ = true;

  nestvm::runtime::VObject* activity_thread_ = nullptr;
  nestvm::runtime::VObject* instrumentation_ = nullptr;
  nestvm::runtime::VObject* base_context_ = nullptr;
  nestvm::runtime::VObject* application_ = nullptr;
  nestvm::runtime::VObject* activity_ = nullptr;
  // AOSP ActivityRecord 栈：startActivity 把旧 Activity 压栈（已 pause/stop），
  // finish 栈顶时出栈并 restart/start/resume 前一个。
  std::vector<nestvm::runtime::VObject*> activity_stack_;
  std::unordered_map<std::string, int> launch_modes_;
  std::unordered_map<std::string, int32_t> activity_themes_;
  int32_t application_theme_ = 0;
  void ApplyActivityTheme(nestvm::runtime::VObject* activity, const std::string& class_name);
  // 延迟收尾表（Pin 保持存活）：stopped=false 表示 onStop 尚未派发；
  // destroy=true 表示该 Activity 是启动新页面时被 finish 掉的旧页面，还欠
  // onStop/onDestroy。由 RunDeferredActivityRetire 在首帧入队后统一结算。
  struct DeferredRetire {
    nestvm::runtime::VObject* activity = nullptr;
    bool stopped = false;
    bool destroy = false;
  };
  std::vector<DeferredRetire> pending_retire_;
  DeferredRetire* FindDeferredRetire(nestvm::runtime::VObject* activity);
  void QueueDeferredStop(nestvm::runtime::VObject* activity);
  DeferredRetire TakeDeferredRetire(nestvm::runtime::VObject* activity);
};

}  // namespace nestvm::framework
