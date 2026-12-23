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
      {"Landroid/app/VmHostDialog;", "show",
       {"Ljava/lang/Object;", "Landroid/view/View;", "I", "I", "I", "F", "Z"}, "V",
       VmDialogShow},
      {"Landroid/app/VmHostDialog;", "dismiss", {"Ljava/lang/Object;"}, "V", VmDialogDismiss},
      {"Landroid/app/VmHostDialog;", "updateWindow", {"Ljava/lang/Object;", "I", "I", "I"}, "V",
       VmDialogUpdateWindow},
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
      {"Landroid/os/VmClock;", "uptimeMillis", {}, "J", SCUptimeMillis},
      {"Landroid/os/VmClock;", "elapsedRealtime", {}, "J", SCElapsedRealtime},
      {"Landroid/os/VmClock;", "elapsedRealtimeNanos", {}, "J",
       SCElapsedRealtimeNanos},
      {"Landroid/os/VmClock;", "sleep", {"J"}, "V", SCSleep},
      {"Landroid/webkit/VmWebViewBridge;", "dispatchJsResult",
       {"I", "I", "Ljava/lang/String;"}, "V", WebViewDispatchJsResult}
  };
  auto bind = [&](VMethod& m) {
    if (m.code != nullptr || m.native_fn != nullptr || m.jni_native_fn != nullptr) return;
    if ((m.access_flags & 0x100) == 0) return;  // 仅 native 方法
    for (const Known& k : kKnown) {
      if (klass->descriptor != k.cls || m.name != k.name || m.return_type != k.ret) continue;
      if (m.param_types != k.params) continue;
      m.native_fn = ToIntrinsicSlot(k.fn);
      return;
    }
  };
  for (VMethod& m : klass->direct_methods) bind(m);
  for (VMethod& m : klass->virtual_methods) bind(m);

  if (klass->descriptor == "Landroid/view/Window;") {
    auto bind_window = [](VMethod& m) {
      if (m.native_fn != nullptr || m.jni_native_fn != nullptr) return;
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
      if (fn != nullptr) m.native_fn = ToIntrinsicSlot(fn);
    };
    for (VMethod& m : klass->direct_methods) bind_window(m);
    for (VMethod& m : klass->virtual_methods) bind_window(m);
  }
}
}  // namespace nestvm::runtime
