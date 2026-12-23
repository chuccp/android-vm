#include "core/builtins_api/activity_window.h"
#include "hostbridge/ui_host_bridge.h"

namespace nestvm::runtime {
namespace {

void Push(HostUiRequestKind kind, int32_t first = 0, int32_t second = 0) {
  PushHostUiRequest({kind, first, second});
}

}  // namespace

Value WindowInsetsHostShow(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n > 0) Push(HostUiRequestKind::kInsetsShow, args[0].i);
  return Value{};
}

Value WindowInsetsHostHide(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n > 0) Push(HostUiRequestKind::kInsetsHide, args[0].i);
  return Value{};
}

Value WindowInsetsHostAppearance(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n > 1) Push(HostUiRequestKind::kInsetsAppearance, args[0].i, args[1].i);
  return Value{};
}

Value WindowInsetsHostSystemUiVisibility(VMState&, VObject*, const Value* args, size_t n,
                                         bool* ok) {
  *ok = true;
  if (n > 0) Push(HostUiRequestKind::kSystemUiVisibility, args[0].i);
  return Value{};
}

Value WindowInsetsHostWindowFlags(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n > 0) Push(HostUiRequestKind::kWindowFlags, args[0].i);
  return Value{};
}

Value WindowInsetsHostStatusBarColor(VMState&, VObject*, const Value* args, size_t n,
                                     bool* ok) {
  *ok = true;
  if (n > 0) Push(HostUiRequestKind::kStatusBarColor, args[0].i);
  return Value{};
}

Value WindowInsetsHostShowIme(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Push(HostUiRequestKind::kImeShow);
  Value result{};
  result.i = 1;
  return result;
}

Value WindowInsetsHostHideIme(VMState&, VObject*, const Value*, size_t, bool* ok) {
  *ok = true;
  Push(HostUiRequestKind::kImeHide);
  Value result{};
  result.i = 1;
  return result;
}

Value WindowInsetsHostApplied(VMState&, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value result{};
  if (n > 0) {
    result.i = HostUiAppliedCount(static_cast<HostUiRequestKind>(args[0].i));
  }
  return result;
}

}  // namespace nestvm::runtime
