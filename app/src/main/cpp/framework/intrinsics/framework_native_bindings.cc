// Framework-owned entries for BindWellKnownNatives. Core keeps JVM natives;
// Android framework seams register their binder through RegisterFrameworkBuiltins.
#include <string>
#include <vector>

#include "core/builtins.h"
#include "core/intrinsic.h"
#include "core/vm_types.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/builtins_api/activity_window.h"

namespace nestvm::runtime {
namespace {
struct Known {
  const char* cls;
  const char* name;
  std::vector<std::string> params;
  const char* ret;
  IntrinsicFn fn;
};
}  // namespace

void BindFrameworkNativeIntrinsics(VClass* klass) {
  if (klass == nullptr) return;
  static const Known kKnown[] = {
      {"Landroid/content/VmIdentity;", "packageName", {}, "Ljava/lang/String;",
       HostIdentityPackageName},
      {"Landroid/content/VmIdentity;", "getActivityInfo",
       {"Landroid/content/ComponentName;", "I"}, "Landroid/content/pm/ActivityInfo;",
       PMGetActivityInfo},
      {"Landroid/app/VmHostDialog;", "show",
       {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "F", "Z"}, "V",
       VmDialogShow},
      {"Landroid/app/VmHostDialog;", "dismiss", {"Ljava/lang/Object;"}, "V", VmDialogDismiss},
      {"Landroid/app/VmHostDialog;", "updateWindow",
       {"Ljava/lang/Object;", "I", "I", "I", "F"}, "V", VmDialogUpdateWindow},
      {"Landroid/widget/VmHostPopupMenu;", "showMenu",
       {"Ljava/lang/Object;", "Landroid/view/View;", "[Ljava/lang/String;"}, "V",
       VmPopupShowMenu},
      {"Landroid/widget/VmHostPopupMenu;", "dismissMenu", {"Ljava/lang/Object;"}, "V",
       VmPopupDismissMenu},
      {"Landroid/widget/VmHostPopupWindow;", "showWindow",
       {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "I"}, "V",
       VmPopupShowWindow},
      {"Landroid/widget/VmHostPopupWindow;", "dismissWindow", {"Ljava/lang/Object;"}, "V",
       VmPopupDismissWindow},
      {"Landroid/view/VmHostWindowInsets;", "show", {"I"}, "V", WindowInsetsHostShow},
      {"Landroid/view/VmHostWindowInsets;", "hide", {"I"}, "V", WindowInsetsHostHide},
      {"Landroid/view/VmHostWindowInsets;", "appearance", {"I", "I"}, "V",
       WindowInsetsHostAppearance},
      {"Landroid/view/VmHostWindowInsets;", "systemUiVisibility", {"I"}, "V",
       WindowInsetsHostSystemUiVisibility},
      {"Landroid/view/VmHostWindowInsets;", "windowFlags", {"I"}, "V",
       WindowInsetsHostWindowFlags},
      {"Landroid/view/VmHostWindowInsets;", "statusBarColor", {"I"}, "V",
       WindowInsetsHostStatusBarColor},
      {"Landroid/view/VmHostWindowInsets;", "showIme", {}, "Z", WindowInsetsHostShowIme},
      {"Landroid/view/VmHostWindowInsets;", "hideIme", {}, "Z", WindowInsetsHostHideIme},
      {"Landroid/view/VmHostWindowInsets;", "appliedCount", {"I"}, "I",
       WindowInsetsHostApplied},
      {"Landroid/util/VmHostLog;", "println", {"I", "Ljava/lang/String;", "Ljava/lang/String;"},
       "I", VmHostLogPrintln},
      {"Landroid/os/VmLooper;", "prepare", {"Z"}, "V", VmLooperPrepare},
      {"Landroid/os/VmLooper;", "myLooper", {}, "Landroid/os/Looper;", VmLooperMyLooper},
      {"Landroid/os/VmLooper;", "getMainLooper", {}, "Landroid/os/Looper;",
       VmLooperGetMainLooper},
      {"Landroid/os/VmLooper;", "prepareForThread", {"Ljava/lang/Thread;"},
       "Landroid/os/Looper;", VmLooperPrepareForThread},
      {"Landroid/os/VmLooper;", "uptimeMillis", {}, "J", VmLooperUptimeMillis},
      {"Landroid/os/VmLooper;", "noteIdleRun", {}, "V", VmLooperNoteIdleRun},
      {"Landroid/os/VmLooper;", "wake", {}, "V", VmLooperWake},
      {"Landroid/os/VmLooper;", "isPumping", {}, "Z", VmLooperIsPumping},
      {"Landroid/os/VmClock;", "uptimeMillis", {}, "J", SCUptimeMillis},
      {"Landroid/os/VmClock;", "elapsedRealtime", {}, "J", SCElapsedRealtime},
      {"Landroid/os/VmClock;", "elapsedRealtimeNanos", {}, "J",
       SCElapsedRealtimeNanos},
      {"Landroid/os/VmClock;", "sleep", {"J"}, "V", SCSleep},
      {"Landroid/webkit/VmWebViewBridge;", "dispatchJsResult",
       {"I", "I", "Ljava/lang/String;"}, "V", WebViewDispatchJsResult},
      {"Landroid/os/VmServiceScheduler;", "dispatch", {"J"}, "V",
       VmServiceSchedulerDispatch}
  };
  auto bind = [&](VMethod& m) {
    if (m.Code() != nullptr || m.NativeFn() != nullptr || m.JniNativeFn() != nullptr) return;
    if ((m.access_flags & 0x100) == 0) return;  // 仅 native 方法
    for (const Known& k : kKnown) {
      if (klass->descriptor != k.cls || m.name != k.name || m.return_type != k.ret) continue;
      if (m.param_types != k.params) continue;
      m.SetNativeFn(ToIntrinsicSlot(k.fn));
      return;
    }
  };
  for (VMethod& m : klass->direct_methods) bind(m);
  for (VMethod& m : klass->virtual_methods) bind(m);

  if (klass->descriptor == "Landroid/view/Window;") {
    auto bind_window = [](VMethod& m) {
      if (m.NativeFn() != nullptr || m.JniNativeFn() != nullptr) return;
      IntrinsicFn fn = nullptr;
      if (m.name == "getDecorView" && m.return_type == "Landroid/view/View;") {
        fn = WindowGetDecorView;
      } else if (m.name == "peekDecorView" && m.return_type == "Landroid/view/View;") {
        fn = WindowPeekDecorView;
      } else if (m.name == "setContentView" && m.return_type == "V") {
        fn = WindowSetContentView;
      } else if (m.name == "getCallback" &&
                 m.return_type == "Landroid/view/Window$Callback;") {
        fn = WindowGetCallback;
      } else if (m.name == "setCallback" && m.return_type == "V") {
        fn = WindowSetCallback;
      } else if (m.name == "setDecorFitsSystemWindows" && m.return_type == "V") {
        fn = WindowSetDecorFitsSystemWindows;
      } else if (m.name == "setNavigationBarColor" && m.return_type == "V") {
        fn = WindowSetStatusBarColor;
      } else if (m.name == "setSoftInputMode" && m.return_type == "V") {
        fn = WindowSetStatusBarColor;
      } else if (m.name == "findViewById" && m.return_type == "Landroid/view/View;") {
        fn = WindowFindViewById;
      }
      if (fn != nullptr) m.SetNativeFn(ToIntrinsicSlot(fn));
    };
    for (VMethod& m : klass->direct_methods) bind_window(m);
    for (VMethod& m : klass->virtual_methods) bind_window(m);
  }

  if (klass->descriptor == "Landroid/media/MediaCodec;") {
    auto bind_codec = [](VMethod& m) {
      if (m.NativeFn() != nullptr || m.JniNativeFn() != nullptr) return;
      IntrinsicFn fn = nullptr;
      const std::string& ret = m.return_type;
      const auto& p = m.param_types;
      if (m.name == "createByCodecName" && m.IsStatic() && ret == "Landroid/media/MediaCodec;" &&
          p == std::vector<std::string>{"Ljava/lang/String;"}) {
        fn = MediaCodecCreateByCodecName;
      } else if (m.name == "configure" && ret == "V" && p.size() == 4 &&
                 p[0] == "Landroid/media/MediaFormat;" &&
                 p[1] == "Landroid/view/Surface;" &&
                 p[2] == "Landroid/media/MediaCrypto;" && p[3] == "I") {
        fn = MediaCodecConfigure;
      } else if (m.name == "start" && ret == "V" && p.empty()) {
        fn = MediaCodecStart;
      } else if (m.name == "stop" && ret == "V" && p.empty()) {
        fn = MediaCodecStop;
      } else if (m.name == "flush" && ret == "V" && p.empty()) {
        fn = MediaCodecFlush;
      } else if (m.name == "release" && ret == "V" && p.empty()) {
        fn = MediaCodecRelease;
      } else if (m.name == "setOutputSurface" && ret == "V" &&
                 p == std::vector<std::string>{"Landroid/view/Surface;"}) {
        fn = MediaCodecSetOutputSurface;
      } else if (m.name == "dequeueInputBuffer" && ret == "I" &&
                 p == std::vector<std::string>{"J"}) {
        fn = MediaCodecDequeueInputBuffer;
      } else if (m.name == "dequeueOutputBuffer" && ret == "I" && p.size() == 2 &&
                 p[0] == "Landroid/media/MediaCodec$BufferInfo;" && p[1] == "J") {
        fn = MediaCodecDequeueOutputBuffer;
      } else if (m.name == "getInputBuffers" && ret == "[Ljava/nio/ByteBuffer;" &&
                 p.empty()) {
        fn = MediaCodecGetInputBuffers;
      } else if (m.name == "getInputBuffer" && ret == "Ljava/nio/ByteBuffer;" &&
                 p == std::vector<std::string>{"I"}) {
        fn = MediaCodecGetInputBuffer;
      } else if (m.name == "getOutputBuffer" && ret == "Ljava/nio/ByteBuffer;" &&
                 p == std::vector<std::string>{"I"}) {
        fn = MediaCodecGetOutputBuffer;
      } else if (m.name == "getOutputFormat" && ret == "Landroid/media/MediaFormat;" &&
                 p.empty()) {
        fn = MediaCodecGetOutputFormat;
      } else if (m.name == "queueInputBuffer" && ret == "V" &&
                 p == std::vector<std::string>{"I", "I", "I", "J", "I"}) {
        fn = MediaCodecQueueInputBuffer;
      } else if (m.name == "queueSecureInputBuffer" && ret == "V" && p.size() == 5 &&
                 p[0] == "I" && p[1] == "I" &&
                 p[2] == "Landroid/media/MediaCodec$CryptoInfo;" && p[3] == "J" &&
                 p[4] == "I") {
        fn = MediaCodecQueueSecureInputBuffer;
      } else if (m.name == "releaseOutputBuffer" && ret == "V" &&
                 p == std::vector<std::string>{"I", "Z"}) {
        fn = MediaCodecReleaseOutputBufferBool;
      } else if (m.name == "releaseOutputBuffer" && ret == "V" &&
                 p == std::vector<std::string>{"I", "J"}) {
        fn = MediaCodecReleaseOutputBufferTime;
      } else if (m.name == "setVideoScalingMode" && ret == "V" &&
                 p == std::vector<std::string>{"I"}) {
        fn = MediaCodecSetVideoScalingMode;
      } else if (m.name == "setParameters" && ret == "V" &&
                 p == std::vector<std::string>{"Landroid/os/Bundle;"}) {
        fn = MediaCodecNoOp;
      } else if (m.name == "setCallback" && ret == "V" && p.size() == 2) {
        fn = MediaCodecSetCallback;
      } else if (m.name == "setOnFrameRenderedListener" && ret == "V" && p.size() == 2) {
        fn = MediaCodecNoOp;
      } else if (m.name == "getMetrics" && ret == "Landroid/os/PersistableBundle;" &&
                 p.empty()) {
        fn = MediaCodecNoOp;
      } else if (m.name == "getName" && ret == "Ljava/lang/String;" && p.empty()) {
        fn = MediaCodecGetName;
      }
      if (fn != nullptr) m.SetNativeFn(ToIntrinsicSlot(fn));
    };
    for (VMethod& m : klass->direct_methods) bind_codec(m);
    for (VMethod& m : klass->virtual_methods) bind_codec(m);
  }

  if (klass->descriptor == "Landroid/os/VmHostCodecEvent;") {
    for (VMethod& m : klass->virtual_methods) {
      if (m.name == "run" && m.return_type == "V" && m.param_types.empty() &&
          m.NativeFn() == nullptr) {
        m.SetNativeFn(ToIntrinsicSlot(VmHostCodecEventRun));
      }
    }
    for (VMethod& m : klass->direct_methods) {
      if (m.name == "run" && m.return_type == "V" && m.param_types.empty() &&
          m.NativeFn() == nullptr) {
        m.SetNativeFn(ToIntrinsicSlot(VmHostCodecEventRun));
      }
    }
  }
}
}  // namespace nestvm::runtime
