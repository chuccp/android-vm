#include "framework/input/ui_bridge_input.h"
#include "core/builtins_api/unsafe.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_view_internal.h"
#include "core/interpreter.h"
#include "hostbridge/popup_bridge.h"
#include "core/runtime_state.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace nestvm::bridge {

using nestvm::runtime::CallVirtual;
using nestvm::runtime::ClickEntry;
using nestvm::runtime::ClickRegistry;
using nestvm::runtime::FindClickEntry;
using nestvm::runtime::FindClickListener;
using nestvm::runtime::FindLongClickListener;
using nestvm::runtime::GuestFlingState;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::Value;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VMState;
using nestvm::runtime::VObject;
using nestvm::runtime::VString;
using nestvm::runtime::object_access::FindInstanceField;
using nestvm::runtime::object_access::GetArrRef;
using nestvm::runtime::object_access::GetIField;
using nestvm::runtime::object_access::GetRefField;
using nestvm::runtime::object_access::SetFField;
using nestvm::runtime::object_access::SetIField;

void NoteGuestView(VMState &state, VObject *view, uint32_t object_id) {
  if (view == nullptr)
    return;
  auto &reg = ClickRegistry(state);
  auto it = reg.find(view);
  if (it == reg.end()) {
    ClickEntry entry;
    entry.view = view;
    it = reg.emplace(view, entry).first;
  }
  it->second.object_id = object_id; // 快照复算同一指针身份，刷新 handle id
  it->second.seen_gen = nestvm::runtime::ClickGen(state);
}

// 快照 walk 边界：walk 内 NoteGuestView 刷新 seen_gen；walk 结束后只保留
// 最近 kKeepGens 个代号内见过的条目（RecyclerView 复用视图在回收/再绑定期
// 间不会丢 listener；彻底离树的旧视图随条目删除一起解除 GC 根）。
void BeginGuestSnapshotWalk(VMState &state) {
  ++nestvm::runtime::ClickGen(state);
}

void EndGuestSnapshotWalk(VMState &state) {
  constexpr uint64_t kKeepGens = 600;
  auto &reg = ClickRegistry(state);
  const uint64_t gen = nestvm::runtime::ClickGen(state);
  for (auto it = reg.begin(); it != reg.end();) {
    if (gen > it->second.seen_gen && gen - it->second.seen_gen > kKeepGens) {
      it = reg.erase(it);
    } else {
      ++it;
    }
  }
}

static bool IsCompoundButtonView(VObject *view) {
  for (VClass *klass = view == nullptr ? nullptr : view->klass;
       klass != nullptr; klass = klass->super_class) {
    if (klass->descriptor == "Landroid/widget/CompoundButton;") return true;
  }
  return false;
}

bool HasGuestClickListener(VMState &state, VObject *view) {
  if (view == nullptr)
    return false;
  if (FindClickListener(state, view) != nullptr)
    return true;
  // Toolbar owns a separate navigation click slot. It is still a real
  // activation listener and participates in the same touch state machine.
  VField *navigation = FindInstanceField(view->klass, "mNavigationClickListener");
  if (navigation != nullptr && GetRefField(view, navigation->offset) != nullptr)
    return true;
  // CompoundButton 族（CheckBox/RadioButton/Switch/ToggleButton 等）：
  // AOSP isClickable 语义由 performClick 承载（toggle + 监听器），即使没有
  // OnClickListener 也必须是可点击/可语义派发的节点。RadioGroup 与
  // CheckedTextView 不是 CompoundButton，不适用这条。
  if (IsCompoundButtonView(view)) return true;
  return false;
}

size_t GuestClickListenerCount(VMState &state) {
  size_t count = 0;
  for (const auto &kv : ClickRegistry(state)) {
    if (kv.second.listener != nullptr)
      count++;
  }
  return count;
}

void ClearGuestClickListeners(VMState &state) { ClickRegistry(state).clear(); }

namespace {
// 只派发当前快照树内的活视图（见 ClickEntry::seen_gen 注释）。
bool IsLiveClickEntry(VMState &state, const ClickEntry &e) {
  return e.view != nullptr && e.seen_gen == nestvm::runtime::ClickGen(state);
}
} // namespace

namespace {

// 可派发点击语义 = 点击监听器 或 工具栏导航监听器（Toolbar.performClick 覆写
// 会把导航点击派发到 setNavigationOnClickListener 的 listener）。
bool HasGuestDispatchListener(VMState &state, VObject *view) {
  return HasGuestClickListener(state, view);
}

// 命中 guest view 后按 AOSP 触摸语义派发：落到不可点击子 View 的触摸会被
// 父链上可点击的祖先消费（子 View 不消费 DOWN）。宿主快照节点可能只是行内
// 文本（如“重新加载”），监听器挂在容器行上；命中节点无监听时沿 mParent
// 上溯到最近的可点击祖先，onClick 收到该祖先（performClick(this)）。
std::string DispatchGuestClick(VMState *vm_state, VObject *target,
                               const std::string &key) {
  auto forceCloseOpenDrawer = [&](VObject *from) {
    VObject *drawer = from;
    for (int depth = 0; drawer != nullptr && depth < 64; depth++) {
      if (drawer->klass != nullptr &&
          drawer->klass->descriptor ==
              "Landroidx/drawerlayout/widget/DrawerLayout;") {
        VField *children_field =
            FindInstanceField(drawer->klass, "mChildren");
        VArray *children =
            children_field == nullptr
                ? nullptr
                : reinterpret_cast<VArray *>(
                      GetRefField(drawer, children_field->offset));
        if (children == nullptr || children->length < 2) return;
        VObject *drawerView = reinterpret_cast<VObject *>(
            GetArrRef(children, children->length - 1));
        if (drawerView == nullptr) return;
        bool insideDrawer = false;
        VObject *cursor = from;
        for (int nested = 0; cursor != nullptr && nested < 64; nested++) {
          if (cursor == drawerView) {
            insideDrawer = true;
            break;
          }
          VField *parent_field =
              FindInstanceField(cursor->klass, "mParent");
          cursor =
              parent_field == nullptr
                  ? nullptr
                  : reinterpret_cast<VObject *>(
                        GetRefField(cursor, parent_field->offset));
        }
        if (!insideDrawer) return;
        Value args[2] = {};
        args[0].ref = reinterpret_cast<ObjHeader *>(drawerView);
        args[1].i = 0;
        if (!CallVirtual(*vm_state, drawer, "closeDrawer",
                         {"Landroid/view/View;", "Z"}, "V", args, 2,
                         nullptr)) {
          vm_state->ClearException();
        }
        return;
      }
      VField *parent_field = FindInstanceField(drawer->klass, "mParent");
      drawer =
          parent_field == nullptr
              ? nullptr
              : reinterpret_cast<VObject *>(
                    GetRefField(drawer, parent_field->offset));
    }
  };
  VObject *click_target = target;
  for (int depth = 0; click_target != nullptr && depth < 64 &&
                      !HasGuestDispatchListener(*vm_state, click_target);
       depth++) {
    VField *pf = FindInstanceField(click_target->klass, "mParent");
    click_target =
        pf != nullptr
            ? reinterpret_cast<VObject *>(GetRefField(click_target, pf->offset))
            : nullptr;
  }
  if (click_target == nullptr ||
      !HasGuestDispatchListener(*vm_state, click_target)) {
    return "dispatched " + key + " listener=0";
  }
  // AOSP 触摸口径：performClick()——CompoundButton 族在覆写里 toggle 并通知
  // OnCheckedChangeListener，普通 View 的 View.performClick 再派发
  // setOnClickListener 登记的 guest listener。直接调 listener.onClick 会跳过
  // CheckBox/RadioButton 的选中态语义。
  if (click_target->klass != nullptr &&
      click_target->klass->descriptor == "Landroid/widget/Toolbar;") {
    VObject* listener = FindClickListener(*vm_state, click_target);
    if (listener != nullptr) {
      Value argument{};
      argument.ref = click_target;
      if (!CallVirtual(*vm_state, listener, "onClick",
                       {"Landroid/view/View;"}, "V", &argument, 1, nullptr)) {
        vm_state->ClearException();
        return "dispatch-error " + key + " toolbar";
      }
      forceCloseOpenDrawer(click_target);
      return "dispatched " + key + " listener=1";
    }
  }
  if (!CallVirtual(*vm_state, click_target, "performClick", {}, "Z", nullptr, 0,
                   nullptr)) {
    std::string diag = "dispatch-error " + key;
    if (vm_state->HasPendingException() &&
        vm_state->pending_exception != nullptr) {
      nestvm::runtime::ObjHeader *ex = vm_state->pending_exception;
      if (ex->klass != nullptr) {
        diag += " " + ex->klass->descriptor;
        for (nestvm::runtime::VClass *k = ex->klass; k != nullptr;
             k = k->super_class) {
          bool found = false;
          for (auto &f : k->instance_fields) {
            if (f.name != "detailMessage")
              continue;
            nestvm::runtime::ObjHeader *msg = nullptr;
            std::memcpy(
                &msg,
                reinterpret_cast<nestvm::runtime::VObject *>(ex)->field_data() +
                    f.offset,
                sizeof(msg));
            if (msg != nullptr) {
              diag +=
                  ": " +
                  static_cast<nestvm::runtime::VString *>(msg)->ToModifiedUtf8();
            }
            found = true;
            break;
          }
          if (found)
            break;
        }
      }
      vm_state->ClearException();
    }
    return diag;
  }
  forceCloseOpenDrawer(click_target);
  return "dispatched " + key + " listener=1";
}

} // namespace

std::string DispatchGuestClickForView(VMState *vm_state, VObject *view) {
  if (vm_state == nullptr || view == nullptr) {
    return "dispatch-error invalid view";
  }
  return DispatchGuestClick(vm_state, view, "touch");
}

std::string InjectGuestClick(VMState *vm_state, int32_t view_id) {
  // 会话外（设备侧宿主点击时 guest VM 通常已收场）：只回通路状态，不触 guest
  // 堆。
  if (vm_state == nullptr) {
    return "channel-ok viewId=" + std::to_string(view_id) +
           " guest-session=absent";
  }
  // viewId -> 登记的 guest view（mId 实时匹配；只认当前快照树内活视图）
  VObject *target = nullptr;
  for (auto &kv : ClickRegistry(*vm_state)) {
    const ClickEntry &e = kv.second;
    if (!IsLiveClickEntry(*vm_state, e))
      continue;
    VField *f = FindInstanceField(e.view->klass, "mId");
    if (f != nullptr && GetIField(e.view, f->offset) == view_id) {
      target = e.view;
      break;
    }
  }
  if (target == nullptr) {
    return "no-view viewId=" + std::to_string(view_id);
  }
  return DispatchGuestClick(vm_state, target,
                            "viewId=" + std::to_string(view_id));
}

std::string InjectGuestObjectClick(VMState *vm_state, uint32_t object_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  // object_id 是快照 handle 的 guest View 身份（mId 为 0 的视图无法按 id 寻址：
  // 多个无 id View 都会命中同一条 mId==0 记录，派发到已被回收的监听器）。
  VObject *target = nullptr;
  for (auto &kv : ClickRegistry(*vm_state)) {
    const ClickEntry &e = kv.second;
    if (IsLiveClickEntry(*vm_state, e) && e.object_id == object_id) {
      target = e.view;
      break;
    }
  }
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  return DispatchGuestClick(vm_state, target,
                            "objectId=" + std::to_string(object_id));
}

namespace {

VObject *FindLiveViewByObjectId(VMState &state, uint32_t object_id) {
  for (auto &kv : ClickRegistry(state)) {
    const ClickEntry &e = kv.second;
    if (IsLiveClickEntry(state, e) && e.object_id == object_id)
      return e.view;
  }
  return nullptr;
}

} // namespace

uint32_t GuestObjectIdForView(VMState &state, VObject *view) {
  for (const auto &[candidate, entry] : ClickRegistry(state)) {
    if (candidate == view)
      return entry.object_id;
  }
  return 0;
}

VObject *FindGuestViewByObjectId(VMState &state, uint32_t object_id) {
  return FindLiveViewByObjectId(state, object_id);
}

std::string InjectGuestObjectFocus(VMState *vm_state, uint32_t object_id,
                                   bool focused) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  if (focused) {
    bool ok = RequestViewFocus(*vm_state, target);
    return std::string("dispatched objectId=") + std::to_string(object_id) +
           " focus=1 accepted=" + (ok ? "1" : "0");
  }
  ClearViewFocus(*vm_state);
  return "dispatched objectId=" + std::to_string(object_id) + " focus=0";
}

namespace {

std::u16string Utf8ToUtf16Local(const std::string &s) {
  std::u16string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = static_cast<unsigned char>(s[i]);
    if (cp < 0x80) {
      out.push_back(static_cast<char16_t>(cp));
      i += 1;
    } else if ((cp & 0xE0) == 0xC0 && i + 1 < s.size()) {
      cp = ((cp & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 2;
    } else if ((cp & 0xF0) == 0xE0 && i + 2 < s.size()) {
      cp = ((cp & 0x0F) << 12) |
           ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 3;
    } else if ((cp & 0xF8) == 0xF0 && i + 3 < s.size()) {
      cp = ((cp & 0x07) << 18) |
           ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3F);
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      i += 4;
    } else {
      i += 1; // 非法字节跳过（宿主输入为合法 UTF-8）
    }
  }
  return out;
}

} // namespace

std::string InjectGuestObjectAdapterClick(VMState *vm_state, uint32_t object_id,
                                          int32_t position, int64_t row_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " adapter-position=" + std::to_string(position) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  Value args[2] = {};
  args[0].i = position;
  args[1].l = row_id;
  Value handled{};
  if (CallVirtual(*vm_state, target, "onHostItemClick", {"I", "J"}, "Z", args,
                  2, &handled) &&
      handled.i != 0) {
    return "dispatched objectId=" + std::to_string(object_id) +
           " item-position=" + std::to_string(position);
  }
  if (vm_state->HasPendingException())
    vm_state->ClearException();
  return DispatchGuestClick(
      vm_state, target,
      "objectId=" + std::to_string(object_id) +
          " adapter-position=" + std::to_string(position));
}

std::string InjectGuestObjectAdapterSelection(VMState *vm_state,
                                              uint32_t object_id,
                                              int32_t position) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " selection-position=" + std::to_string(position) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = position;
  Value handled{};
  if (!CallVirtual(*vm_state, target, "onHostItemSelected", {"I"}, "Z", &arg, 1,
                   &handled)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " item-selected=" + std::to_string(position) +
         " handled=" + (handled.i != 0 ? "1" : "0");
}

std::string InjectGuestObjectLongClick(VMState *vm_state, uint32_t object_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value r{};
  if (!CallVirtual(*vm_state, target, "performLongClick", {}, "Z", nullptr, 0,
                   &r)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " long=" + (r.i != 0 ? "1" : "0");
}

std::string InjectGuestObjectText(VMState *vm_state, uint32_t object_id,
                                  const std::string &text) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  VString *s = vm_state->linker->AllocString(Utf8ToUtf16Local(text));
  if (s == nullptr)
    return "alloc-error objectId=" + std::to_string(object_id);
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader *>(s);
  // setText 内建 intrinsic 会同步通知 TextWatcher（before/on/after 三回调）。
  if (!CallVirtual(*vm_state, target, "setText", {"Ljava/lang/CharSequence;"},
                   "V", &arg, 1, nullptr)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " text-len=" + std::to_string(text.size());
}

std::string InjectGuestWebViewEvent(VMState *vm_state, uint32_t object_id,
                                    int32_t type, const std::string &url,
                                    const std::string &extra,
                                    const std::string &extra2, int32_t progress) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  VString *url_s = vm_state->linker->AllocString(Utf8ToUtf16Local(url));
  VString *extra_s = vm_state->linker->AllocString(Utf8ToUtf16Local(extra));
  VString *extra2_s = vm_state->linker->AllocString(Utf8ToUtf16Local(extra2));
  if (url_s == nullptr || extra_s == nullptr || extra2_s == nullptr)
    return "alloc-error objectId=" + std::to_string(object_id);
  Value args[5]{};
  args[0].i = type;
  args[1].ref = reinterpret_cast<ObjHeader *>(url_s);
  args[2].ref = reinterpret_cast<ObjHeader *>(extra_s);
  args[3].ref = reinterpret_cast<ObjHeader *>(extra2_s);
  args[4].i = progress;
  const bool ok = CallVirtual(
      *vm_state, target, "dispatchHostWebViewEvent",
      {"I", "Ljava/lang/String;", "Ljava/lang/String;", "Ljava/lang/String;", "I"},
      "V", args, 5, nullptr);
  if (!ok) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id) +
           " type=" + std::to_string(type);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " type=" + std::to_string(type);
}

std::string InjectGuestObjectSeek(VMState *vm_state, uint32_t object_id,
                                  int32_t progress, int32_t phase) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  bool ok = false;
  if (phase == 1) {
    ok = CallVirtual(*vm_state, target, "onHostStartTrackingTouch", {}, "V",
                     nullptr, 0, nullptr);
  } else if (phase == 2) {
    ok = CallVirtual(*vm_state, target, "onHostStopTrackingTouch", {}, "V",
                     nullptr, 0, nullptr);
  } else {
    Value arg{};
    arg.i = progress;
    ok = CallVirtual(*vm_state, target, "onHostProgressChanged", {"I"}, "V",
                     &arg, 1, nullptr);
    if (!ok) {
      if (vm_state->HasPendingException())
        vm_state->ClearException();
      // 非 SeekBar 目标（无 lib 回灌方法）退化为程序化 setProgress。
      ok = CallVirtual(*vm_state, target, "setProgress", {"I"}, "V", &arg, 1,
                       nullptr);
    }
  }
  if (!ok) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id) +
           " phase=" + std::to_string(phase);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " seek-phase=" + std::to_string(phase) +
         " value=" + std::to_string(progress);
}

bool HasGuestLongClickListener(VMState &state, VObject *view) {
  if (view == nullptr)
    return false;
  return FindLongClickListener(state, view) != nullptr;
}

std::string InjectGuestObjectRating(VMState *vm_state, uint32_t object_id,
                                   int32_t milli_rating) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.f = static_cast<float>(milli_rating) / 1000.0f;
  if (!CallVirtual(*vm_state, target, "onHostRatingChanged", {"F"}, "V", &arg,
                   1, nullptr)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " rating-milli=" + std::to_string(milli_rating);
}

std::string InjectGuestObjectScroll(VMState *vm_state, uint32_t object_id,
                                    int32_t x, int32_t y) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  Value args[2] = {};
  args[0].i = x;
  args[1].i = y;
  if (!CallVirtual(*vm_state, target, "scrollTo", {"I", "I"}, "V", args, 2,
                   nullptr)) {
    std::string diag = "dispatch-error objectId=" + std::to_string(object_id) +
                       " scroll";
    if (vm_state->HasPendingException() &&
        vm_state->pending_exception != nullptr) {
      nestvm::runtime::ObjHeader *ex = vm_state->pending_exception;
      if (ex->klass != nullptr) {
        diag += " " + ex->klass->descriptor;
      }
      vm_state->ClearException();
    }
    return diag;
  }
  return "dispatched objectId=" + std::to_string(object_id) + " scroll=" +
         std::to_string(x) + "," + std::to_string(y);
}

std::string InjectGuestObjectDrawer(VMState *vm_state, uint32_t object_id,
                                    bool open) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = open ? 1 : 0;
  bool dispatched = CallVirtual(*vm_state, target, "onHostDrawerStateChanged",
                                {"Z"}, "V", &arg, 1, nullptr);
  if (!dispatched) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    // 回落到真实 androidx DrawerLayout API：guest 用的是 app 自带实现，
    // 并没有 lib 版那套 onHostDrawerStateChanged 钩子（实测 dispatch-error）。
    // Gravity.START=0x00800003，再试 Gravity.LEFT=3 覆盖绝对左抽屉。
    const int32_t gravities[] = {0x00800003, 3};
    const char *method = open ? "openDrawer" : "closeDrawer";
    // Prefer the two-argument API with animate=false: the host already owns
    // the follow-finger/settle animation and only needs the guest layout to
    // reach its final open/closed state without a competing guest animation.
    for (int32_t gravity : gravities) {
      Value fast_args[2] = {};
      fast_args[0].i = gravity;
      fast_args[1].i = 0;
      if (CallVirtual(*vm_state, target, method, {"I", "Z"}, "V",
                      fast_args, 2, nullptr)) {
        dispatched = true;
        break;
      }
      if (vm_state->HasPendingException()) vm_state->ClearException();
    }
    if (!dispatched) {
      for (int32_t gravity : gravities) {
        Value gargs[1] = {};
        gargs[0].i = gravity;
        if (CallVirtual(*vm_state, target, method, {"I"}, "V", gargs, 1,
                        nullptr)) {
          dispatched = true;
          break;
        }
        if (vm_state->HasPendingException()) vm_state->ClearException();
      }
    }
  }
  if (!dispatched) {
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " drawer-open=" + (open ? "1" : "0");
}

std::string InjectGuestObjectMenuClick(VMState *vm_state, uint32_t object_id,
                                       int32_t index) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = index;
  if (!CallVirtual(*vm_state, target, "onHostMenuItemClick", {"I"}, "V", &arg,
                   1, nullptr)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id) +
           " index=" + std::to_string(index);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " menu-index=" + std::to_string(index);
}

std::string InjectGuestObjectFields(VMState *vm_state, uint32_t object_id,
                                    int32_t a, int32_t b, int32_t c) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject *target = FindLiveViewByObjectId(*vm_state, object_id);
  if (target == nullptr)
    return "no-view objectId=" + std::to_string(object_id);
  Value args[3] = {};
  args[0].i = a;
  args[1].i = b;
  args[2].i = c;
  if (!CallVirtual(*vm_state, target, "onHostFieldsChanged", {"I", "I", "I"},
                   "V", args, 3, nullptr)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " fields=" + std::to_string(a) + "," + std::to_string(b) + "," +
         std::to_string(c);
}

std::string InjectGuestObjectPopup(VMState *vm_state, uint32_t token,
                                   int32_t kind, int32_t index) {
  if (vm_state == nullptr) {
    return "channel-ok token=" + std::to_string(token) +
           " guest-session=absent";
  }
  VObject *target = nestvm::runtime::FindPopupByToken(*vm_state, token);
  if (target == nullptr) {
    if (kind == 1 && nestvm::runtime::CancelDialogByToken(*vm_state, token)) {
      return "dispatched token=" + std::to_string(token) + " dialog-cancelled";
    }
    return "no-popup token=" + std::to_string(token);
  }
  if (kind == 0) {
    Value arg{};
    arg.i = index;
    if (!CallVirtual(*vm_state, target, "onHostMenuItemClick", {"I"}, "V", &arg,
                     1, nullptr)) {
      if (vm_state->HasPendingException())
        vm_state->ClearException();
      return "dispatch-error token=" + std::to_string(token) +
             " index=" + std::to_string(index);
    }
    return "dispatched token=" + std::to_string(token) +
           " menu-index=" + std::to_string(index);
  }
  // kind=1：宿主外点关闭 —— 通知 guest（OnDismissListener）并摘掉叠加窗口。
  if (!CallVirtual(*vm_state, target, "onHostDismissed", {}, "V", nullptr, 0,
                   nullptr)) {
    if (vm_state->HasPendingException())
      vm_state->ClearException();
  }
  nestvm::runtime::DismissPopupWindow(*vm_state, target);
  nestvm::runtime::UnregisterPopup(*vm_state, target);
  return "dispatched token=" + std::to_string(token) + " dismissed";
}

} // namespace nestvm::bridge
