#include "framework/input/ui_bridge_input.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include "core/interpreter.h"
#include "framework/intrinsics/framework_builtins.h"
#include "core/session_data.h"
#include "core/builtins_api/unsafe.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/view.h"
#include "core/lib_object_factory.h"
#include "core/object_access.h"
#include "model/input_types.h"

namespace nestvm::bridge {

namespace session = nestvm::session;
using nestvm::runtime::CallVirtual;
using nestvm::runtime::object_access::FindInstanceField;
using nestvm::runtime::object_access::GetArrRef;
using nestvm::runtime::object_access::GetIField;
using nestvm::runtime::object_access::GetRefField;
using nestvm::runtime::GuestFlingState;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::object_access::SetIField;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VMState;
using nestvm::runtime::VObject;
using nestvm::runtime::Value;

namespace {

struct OverscrollSessionState {
  std::mutex mu;
  bool has_overscroll = false;
  uint32_t overscroll_object_id = 0;
  int32_t overscroll_x = 0;
  int32_t overscroll_y = 0;
};
inline OverscrollSessionState& OverscrollState() {
  return nestvm::runtime::SessionData<OverscrollSessionState>();
}
#define g_overscroll_mu (OverscrollState().mu)
#define g_has_overscroll (OverscrollState().has_overscroll)
#define g_overscroll_object_id (OverscrollState().overscroll_object_id)
#define g_overscroll_x (OverscrollState().overscroll_x)
#define g_overscroll_y (OverscrollState().overscroll_y)

int32_t TouchViewInt(VObject* view, const char* name, int32_t fallback = 0) {
  if (view == nullptr) return fallback;
  VField* field = FindInstanceField(view->klass, name);
  return field == nullptr ? fallback : GetIField(view, field->offset);
}

float TouchViewFloat(VObject* view, const char* name, float fallback = 0.0f) {
  if (view == nullptr) return fallback;
  VField* field = FindInstanceField(view->klass, name);
  if (field == nullptr) return fallback;
  float value = fallback;
  std::memcpy(&value, view->field_data() + field->offset, sizeof(value));
  return value;
}

bool IsHostBackedView(VObject* view) {
  VField* field = view == nullptr || view->klass == nullptr
      ? nullptr : FindInstanceField(view->klass, "__hostHandle");
  if (field == nullptr) return false;
  int64_t handle = 0;
  std::memcpy(&handle, view->field_data() + field->offset, sizeof(handle));
  return handle != 0;
}

int32_t TouchScrollValue(VObject* view, const char* name) {
  if (view == nullptr) return 0;
  VField* field = FindInstanceField(view->klass, name);
  if (field == nullptr) return 0;
  const int32_t value = GetIField(view, field->offset);
  return value < 0 ? 0 : value;
}

struct TouchHit {
  VObject* view = nullptr;
  float local_x = 0.0f;
  float local_y = 0.0f;
};
void SetMotionInt(VObject* event, const char* name, int32_t value) {
  VField* field = FindInstanceField(event->klass, name);
  if (field != nullptr) SetIField(event, field->offset, value);
}

void SetMotionFloats(VObject* event, const char* name, const float* values, int count) {
  VField* field = FindInstanceField(event->klass, name);
  if (field == nullptr) return;
  VArray* array = reinterpret_cast<VArray*>(GetRefField(event, field->offset));
  if (array == nullptr || array->length < count) return;
  for (int i = 0; i < count; ++i) {
    uint32_t bits = 0;
    std::memcpy(&bits, values + i, sizeof(bits));
    array->store_raw(i, bits);
  }
}

void SetMotionInts(VObject* event, const char* name, const int32_t* values, int count) {
  VField* field = FindInstanceField(event->klass, name);
  if (field == nullptr) return;
  VArray* array = reinterpret_cast<VArray*>(GetRefField(event, field->offset));
  if (array == nullptr || array->length < count) return;
  for (int i = 0; i < count; ++i) {
    array->store_raw(i, static_cast<uint32_t>(values[i]));
  }
}

std::string DispatchTouchTo(VMState& state, VObject* view, const session::TouchEvent& source,
                            float local_x, float local_y) {
  Value args[5] = {};
  args[0].l = source.down_time;
  args[1].l = source.event_time;
  args[2].i = source.action;
  args[3].f = local_x;
  args[4].f = local_y;
  bool created = false;
  VObject* event = nestvm::runtime::NewLibObject(
      state, "Landroid/view/MotionEvent;", {"J", "J", "I", "F", "F"}, args, 5,
      &created);
  if (event == nullptr || !created) return "touch-event-alloc-failed";
  SetMotionInt(event, "mPointerCount", source.pointer_count);
  SetMotionInt(event, "mMetaState", source.meta_state);
  SetMotionInt(event, "mSource", source.source);
  SetMotionInt(event, "mFlags", source.flags);
  float xs[16] = {};
  float ys[16] = {};
  int32_t ids[16] = {};
  for (int i = 0; i < source.pointer_count; ++i) {
    xs[i] = source.xs[i] - (source.xs[0] - local_x);
    ys[i] = source.ys[i] - (source.ys[0] - local_y);
    ids[i] = source.pointer_ids[i];
  }
  SetMotionFloats(event, "mX", xs, source.pointer_count);
  SetMotionFloats(event, "mY", ys, source.pointer_count);
  SetMotionFloats(event, "mRawX", xs, source.pointer_count);
  SetMotionFloats(event, "mRawY", ys, source.pointer_count);
  SetMotionInts(event, "mPointerIds", ids, source.pointer_count);
  // AOSP motion batching：填入合并前被跳过的历史采样（坐标同当前样本做窗口->视图变换）。
  const int32_t hist = source.history_size;
  if (hist > 0 && hist <= session::TouchEvent::kMaxHistory) {
    SetMotionInt(event, "mHistorySize", hist);
    float hist_x[session::TouchEvent::kMaxHistory * 16] = {};
    float hist_y[session::TouchEvent::kMaxHistory * 16] = {};
    long long hist_t[session::TouchEvent::kMaxHistory] = {};
    const int32_t data_count = hist * 16;
    for (int32_t pos = 0; pos < hist; ++pos) {
      const session::TouchHistorySample& sample = source.history[pos];
      hist_t[pos] = static_cast<long long>(sample.event_time);
      for (int i = 0; i < source.pointer_count && i < 16; ++i) {
        hist_x[pos * 16 + i] = sample.xs[i] - (source.xs[0] - local_x);
        hist_y[pos * 16 + i] = sample.ys[i] - (source.ys[0] - local_y);
      }
    }
    SetMotionFloats(event, "mHistoricalX", hist_x, data_count);
    SetMotionFloats(event, "mHistoricalY", hist_y, data_count);
    if (VField* time_field = FindInstanceField(event->klass, "mHistoricalEventTime")) {
      VArray* array = reinterpret_cast<VArray*>(GetRefField(event, time_field->offset));
      if (array != nullptr && array->length >= hist) {
        for (int32_t pos = 0; pos < hist; ++pos) {
          array->store_raw(pos, static_cast<uint64_t>(hist_t[pos]));
        }
      }
    }
  }

  __android_log_print(ANDROID_LOG_INFO, "NestVmTouchPre",
                      "dispatch local=%.1f,%.1f motionY0=%.1f viewptr=%p eventptr=%p",
                      local_x, local_y, ys[0], (void*)view, (void*)event);
  Value event_arg{};
  event_arg.ref = reinterpret_cast<ObjHeader*>(event);
  Value handled{};
  bool ok = CallVirtual(state, view, "dispatchTouchEvent",
                        {"Landroid/view/MotionEvent;"}, "Z", &event_arg, 1, &handled);
  if (!ok) {
#if defined(__ANDROID__)
    if (state.pending_exception != nullptr &&
        state.pending_exception->klass != nullptr) {
      std::string message = state.pending_exception->klass->descriptor;
      VObject* exception =
          reinterpret_cast<VObject*>(state.pending_exception.get());
      for (VClass* cursor = exception->klass; cursor != nullptr;
           cursor = cursor->super_class) {
        for (const auto& field : cursor->instance_fields) {
          if (field.name != "detailMessage") continue;
          ObjHeader* value = GetRefField(exception, field.offset);
          if (value != nullptr) {
            message += ": " +
                static_cast<nestvm::runtime::VString*>(value)->ToModifiedUtf8();
          }
          break;
        }
      }
      __android_log_print(ANDROID_LOG_INFO, "NestVmTouch",
                          "dispatch failed: %s", message.c_str());
    }
#endif
    if (state.HasPendingException()) state.ClearException();
    return "touch-dispatch-error";
  }
  return handled.i != 0 ? "handled" : "unhandled";
}

bool IsScrollableGuestView(VObject* view, bool* horizontal) {
  for (VClass* klass = view == nullptr ? nullptr : view->klass; klass != nullptr;
       klass = klass->super_class) {
    const std::string& name = klass->descriptor;
    if (name.find("HorizontalScrollView") != std::string::npos ||
        name.find("ViewPager") != std::string::npos) {
      *horizontal = true;
      return true;
    }
    if (name.find("ScrollView") != std::string::npos ||
        name.find("ListView") != std::string::npos ||
        name.find("RecyclerView") != std::string::npos ||
        name.find("NestedScrollView") != std::string::npos) {
      *horizontal = false;
      return true;
    }
  }
  return false;
}

}  // namespace

std::string DispatchGuestTouchEvent(VMState* vm_state, VObject* content,
                                    const session::TouchEvent& event) {
  if (vm_state == nullptr || content == nullptr || event.pointer_count <= 0) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmTouchPre",
                        "early-return vm=%p content=%p ptrs=%d action=%d",
                        (void*)vm_state, (void*)content, (int)event.pointer_count,
                        (int)(event.action & 0xff));
    return "channel-ok touch guest-session=absent";
  }
  VMState& state = *vm_state;
  const int32_t action = event.action & 0xff;
  // AOSP 语义：输入事件只投递给窗口根视图 content，由 ViewGroup.dispatchTouchEvent
  // 按子树顺序完成命中（transformPointToViewLocal）/拦截（onInterceptTouchEvent）/
  // 目标跟踪与 ACTION_CANCEL；滚动、惯性、点击全部由控件自身触摸实现承接。
  // 坐标使用窗口坐标系（content 位于窗口原点），与直装 ViewRootImpl 投递一致。
  // 根视图自身在窗口里的偏移（通常为 0）先换算到 content 本地坐标，
  // 之后由 ViewGroup.dispatchTouchEvent 逐层减去 child.mLeft/mScroll。
  const int pre_left = TouchViewInt(content, "mLeft");
  const int pre_top = TouchViewInt(content, "mTop");
  const float pre_tx = TouchViewFloat(content, "mTranslationX");
  const float pre_ty = TouchViewFloat(content, "mTranslationY");
  const float raw_x0 = event.xs[0];
  const float raw_y0 = event.ys[0];
  const float root_x = raw_x0 - static_cast<float>(pre_left) - pre_tx;
  const float root_y = raw_y0 - static_cast<float>(pre_top) - pre_ty;
  volatile float root_y_saved = root_y;
  __android_log_print(ANDROID_LOG_INFO, "NestVmTouchPre",
                      "raw=%.1f,%.1f left=%d top=%d tx=%.1f ty=%.1f root=%.1f,%.1f ptr=%p",
                      raw_x0, raw_y0, pre_left, pre_top, pre_tx, pre_ty, root_x, root_y,
                      (void*)content);
  const std::string status = DispatchTouchTo(state, content, event, root_x, root_y);
  if (action == 0 || action == 1 || action == 3) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmTouch",
                        "action=%d status=%s xy=%.1f,%.1f saved=%.1f raw=%.1f,%.1f top=%d tr=%.1f root=%s",
                        action, status.c_str(), root_x, root_y, (float)root_y_saved,
                        event.xs[0], event.ys[0], TouchViewInt(content, "mTop"),
                        TouchViewFloat(content, "mTranslationY"),
                        content->klass ? content->klass->descriptor.c_str() : "?");
  }
  if (status != "handled" && action == 0) {
    int child_count = TouchViewInt(content, "mChildrenCount", -1);
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "NestVmTouchDbg root=%s ptr=%p l=%d t=%d w=%d h=%d sx=%d sy=%d tr=%.1f,%.1f vis=%d kids=%d xy=%.1f,%.1f",
        content->klass ? content->klass->descriptor.c_str() : "?",
        (void*)content, TouchViewInt(content, "mLeft"), TouchViewInt(content, "mTop"),
        TouchViewInt(content, "mRight") - TouchViewInt(content, "mLeft"),
        TouchViewInt(content, "mBottom") - TouchViewInt(content, "mTop"),
        TouchViewInt(content, "mScrollX"), TouchViewInt(content, "mScrollY"),
        TouchViewFloat(content, "mTranslationX"), TouchViewFloat(content, "mTranslationY"),
        TouchViewInt(content, "mVisibility", -1), child_count, root_x, root_y);
    __android_log_print(ANDROID_LOG_INFO, "NestVmTouchDbg", "%s", buf);
    if (VField* f = FindInstanceField(content->klass, "mChildren")) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(content, f->offset));
      if (arr != nullptr) {
        for (int i = 0; i < arr->length && i < 8; ++i) {
          VObject* c = reinterpret_cast<VObject*>(GetArrRef(arr, i));
          if (c == nullptr || c->klass == nullptr) continue;
          int lx = TouchViewInt(c, "mLeft"), ty = TouchViewInt(c, "mTop");
          int r = TouchViewInt(c, "mRight"), b = TouchViewInt(c, "mBottom");
          std::snprintf(buf, sizeof(buf),
              "NestVmTouchDbg  child[%d] %s l=%d t=%d r=%d b=%d vis=%d click=%d",
              i, c->klass->descriptor.c_str(), lx, ty, r, b,
              TouchViewInt(c, "mVisibility", -1), TouchViewInt(c, "mClickable", -1));
          __android_log_print(ANDROID_LOG_INFO, "NestVmTouchDbg", "%s", buf);
        }
      }
    }
  }
  if (action == 0) {
    state.guest.input.pointer_down_time = event.down_time;
    state.guest.input.pointer_handled = status == "handled";
  } else if (action == 1 || action == 3) {
    state.guest.input.pointer_handled = false;
  }
  state.guest.input.pointer_last_global_x = event.xs[0];
  state.guest.input.pointer_last_global_y = event.ys[0];
  return "touch action=" + std::to_string(action) + " pointers=" +
         std::to_string(event.pointer_count) + " root -> " + status;
}

void StoreGuestOverscroll(VMState& state, VObject* view, int32_t x, int32_t y) {
  const uint32_t object_id = GuestObjectIdForView(state, view);
  if (object_id == 0) return;
  std::lock_guard<std::mutex> lock(g_overscroll_mu);
  g_has_overscroll = true;
  g_overscroll_object_id = object_id;
  g_overscroll_x = x;
  g_overscroll_y = y;
}

bool TakeGuestOverscroll(uint32_t* object_id, int32_t* x, int32_t* y) {
  std::lock_guard<std::mutex> lock(g_overscroll_mu);
  if (!g_has_overscroll) return false;
  if (object_id != nullptr) *object_id = g_overscroll_object_id;
  if (x != nullptr) *x = g_overscroll_x;
  if (y != nullptr) *y = g_overscroll_y;
  g_has_overscroll = false;
  return true;
}

bool AdvanceGuestFlings(VMState* vm_state, int64_t elapsed_ms) {
  if (vm_state == nullptr || elapsed_ms <= 0) return false;
  if (vm_state->guest.input.overscroll_snapshot_seen &&
      vm_state->guest.input.overscroll_age_ms >= 0) {
    vm_state->guest.input.overscroll_age_ms += static_cast<int32_t>(elapsed_ms);
    if (vm_state->guest.input.overscroll_age_ms >= 400) {
      vm_state->guest.input.view_overscroll.clear();
      vm_state->guest.input.overscroll_age_ms = -1;
      vm_state->guest.input.overscroll_snapshot_seen = false;
      RequestGuestLayout(*vm_state);
    }
  }
  auto& flings = vm_state->guest.input.active_flings;
  bool changed = false;
  for (auto it = flings.begin(); it != flings.end();) {
    GuestFlingState& fling = *it;
    if (fling.view == nullptr) {
      it = flings.erase(it);
      continue;
    }
    const float dx = -fling.velocity_x * elapsed_ms / 1000.0f;
    const float dy = -fling.velocity_y * elapsed_ms / 1000.0f;
    bool horizontal = false;
    IsScrollableGuestView(fling.view, &horizontal);
    vm_state->guest.input.view_overscroll.erase(fling.view);
    const int32_t before_x = TouchViewInt(fling.view, "mScrollX");
    const int32_t before_y = TouchViewInt(fling.view, "mScrollY");
    Value args[2] = {};
    args[0].i = horizontal ? static_cast<int32_t>(std::lround(dx)) : 0;
    args[1].i = horizontal ? 0 : static_cast<int32_t>(std::lround(dy));
    if (!CallVirtual(*vm_state, fling.view, "scrollBy", {"I", "I"}, "V",
                     args, 2, nullptr)) {
      if (vm_state->HasPendingException()) vm_state->ClearException();
    } else {
      const int32_t after_x = TouchViewInt(fling.view, "mScrollX");
      const int32_t after_y = TouchViewInt(fling.view, "mScrollY");
      const int32_t consumed = horizontal ? after_x - before_x : after_y - before_y;
      const int32_t pending = (horizontal ? args[0].i : args[1].i) - consumed;
      changed = consumed != 0;
      if (pending != 0) {
        Value over[9] = {};
        over[0].i = horizontal ? pending : 0;
        over[1].i = horizontal ? 0 : pending;
        over[2].i = horizontal ? after_x : 0;
        over[3].i = horizontal ? 0 : after_y;
        over[4].i = horizontal ? std::abs(pending) + 1 : 0;
        over[5].i = horizontal ? 0 : std::abs(pending) + 1;
        over[6].i = 48;
        over[7].i = 48;
        over[8].i = 0;
        if (!CallVirtual(*vm_state, fling.view, "overScrollBy",
                         {"I", "I", "I", "I", "I", "I", "I", "I", "Z"},
                         "Z", over, 9, nullptr) &&
            vm_state->HasPendingException()) {
          vm_state->ClearException();
        }
        if (vm_state->guest.input.view_overscroll.find(fling.view) ==
            vm_state->guest.input.view_overscroll.end()) {
          bool over_ok = false;
          nestvm::runtime::ViewOverScrollBy(
              *vm_state, fling.view, over, 9, &over_ok);
        }
        StoreGuestOverscroll(
            *vm_state, fling.view, horizontal ? pending : 0,
            horizontal ? 0 : pending);
      }
    }
    const float decay = std::pow(0.90f, static_cast<float>(elapsed_ms) / 16.0f);
    fling.velocity_x *= decay;
    fling.velocity_y *= decay;
    fling.elapsed_ms += static_cast<int32_t>(elapsed_ms);
    if (std::hypot(fling.velocity_x, fling.velocity_y) < 50.0f ||
        fling.elapsed_ms > 1500) {
      if (vm_state->guest.input.view_overscroll.find(fling.view) !=
          vm_state->guest.input.view_overscroll.end()) {
        vm_state->guest.input.overscroll_age_ms = 0;
      }
      it = flings.erase(it);
    } else {
      ++it;
    }
  }
  return changed;
}

std::string DispatchGuestKeyEvent(VMState* vm_state, VObject* content,
                                  const session::GuestKeyEvent& source) {
  if (vm_state == nullptr || content == nullptr) {
    return "channel-ok key guest-session=absent";
  }
  Value args[10] = {};
  args[0].l = source.down_time;
  args[1].l = source.event_time;
  args[2].i = source.action;
  args[3].i = source.key_code;
  args[4].i = source.repeat_count;
  args[5].i = source.meta_state;
  args[6].i = source.device_id;
  args[7].i = source.scan_code;
  args[8].i = source.flags;
  args[9].i = source.source;
  bool created = false;
  VObject* event = nestvm::runtime::NewLibObject(
      *vm_state, "Landroid/view/KeyEvent;",
      {"J", "J", "I", "I", "I", "I", "I", "I", "I", "I"}, args, 10,
      &created);
  if (event == nullptr || !created) return "key-event-alloc-failed";
  Value event_arg{};
  event_arg.ref = reinterpret_cast<ObjHeader*>(event);

  VField* context_field = FindInstanceField(content->klass, "mContext");
  VObject* activity = context_field == nullptr
                          ? nullptr
                          : reinterpret_cast<VObject*>(
                                GetRefField(content, context_field->offset));
  bool is_activity = false;
  for (VClass* klass = activity == nullptr ? nullptr : activity->klass;
       klass != nullptr; klass = klass->super_class) {
    if (klass->descriptor == "Landroid/app/Activity;") {
      is_activity = true;
      break;
    }
  }
  if (!is_activity) activity = nullptr;

  // Activity.dispatchKeyEvent is the first stop on Android's key path. The
  // app uses it to restore a default focus when no usable view is focused.
  if (activity != nullptr) {
    Value handled{};
    if (CallVirtual(*vm_state, activity, "dispatchKeyEvent",
                    {"Landroid/view/KeyEvent;"}, "Z", &event_arg, 1,
                    &handled)) {
      if (handled.i != 0) {
        return "key action=" + std::to_string(source.action) +
               " code=" + std::to_string(source.key_code) +
               " -> activity-handled";
      }
    } else if (vm_state->HasPendingException()) {
      vm_state->ClearException();
    }
  }

  auto current_focus = [&]() -> VObject* {
    if (activity != nullptr) {
      Value current{};
      if (CallVirtual(*vm_state, activity, "getCurrentFocus", {},
                      "Landroid/view/View;", nullptr, 0, &current)) {
        if (current.ref != nullptr) {
          return reinterpret_cast<VObject*>(current.ref);
        }
      } else if (vm_state->HasPendingException()) {
        vm_state->ClearException();
      }
    }
    return vm_state->guest.view.focused_view;
  };

  VObject* focused = current_focus();
  VObject* target = focused != nullptr ? focused : content;
  std::string status = "unhandled";
  // Android dispatches a key event to the focused child only; the parent's
  // onKey listener is not consulted while a descendant owns focus. Walking
  // the whole parent chain here let a focused ScrollView's arrow handler steal
  // keys from the poster/card children that were just focused.
  if (target != nullptr) {
    Value handled{};
    if (!CallVirtual(*vm_state, target, "dispatchKeyEvent",
                     {"Landroid/view/KeyEvent;"}, "Z", &event_arg, 1,
                     &handled)) {
      if (vm_state->HasPendingException()) vm_state->ClearException();
    } else if (handled.i != 0) {
      status = "handled";
    }
  }
  if (status == "unhandled" && (source.action == 0 || source.action == 1) &&
      activity != nullptr) {
    Value activity_args[2] = {};
    activity_args[0].i = source.key_code;
    activity_args[1] = event_arg;
    Value handled{};
    const char* method = source.action == 0 ? "onKeyDown" : "onKeyUp";
    if (CallVirtual(*vm_state, activity, method,
                    {"I", "Landroid/view/KeyEvent;"}, "Z",
                    activity_args, 2, &handled)) {
      if (handled.i != 0) status = "activity-onkey-handled";
    } else if (vm_state->HasPendingException()) {
      vm_state->ClearException();
    }
  }

  // Android Activity 的默认返回语义：BACK 抬起且窗口/焦点链未消费时调用
  // Activity.onBackPressed()（子类可 override；默认实现 finish 当前 Activity）。
  if (status == "unhandled" && source.key_code == 4 && source.action == 1 &&
      activity != nullptr) {
    Value ignored{};
    if (CallVirtual(*vm_state, activity, "onBackPressed", {}, "V", nullptr, 0,
                    &ignored)) {
      status = "activity-onBackPressed";
    } else {
      if (vm_state->HasPendingException()) vm_state->ClearException();
      // 默认 Activity.onBackPressed 语义：finish 当前 Activity 回退到栈内上一页。
      nestvm::runtime::SetPendingActivityFinish(*vm_state, activity);
      status = "activity-finish-default";
    }
  }

  // ViewRootImpl normally turns an unhandled D-pad press into a focus move.
  // DispatchGuestKeyEvent used to stop at the key listeners, leaving focus
  // frozen on hardware keyboards. Keep the same directional mapping as the
  // framework's focus search.
  if (status == "unhandled" && source.action == 0) {
    int direction = 0;
    switch (source.key_code) {
      case 19: direction = 0x21; break;  // DPAD_UP -> View.FOCUS_UP
      case 20: direction = 0x82; break;  // DPAD_DOWN -> View.FOCUS_DOWN
      case 21: direction = 0x11; break;  // DPAD_LEFT -> View.FOCUS_LEFT
      case 22: direction = 0x42; break;  // DPAD_RIGHT -> View.FOCUS_RIGHT
      default: break;
    }
    if (direction != 0) {
      VObject* current = current_focus();
      if (current != nullptr) {
        Value search_args[1] = {};
        search_args[0].i = direction;
        Value next{};
        if (CallVirtual(*vm_state, current, "focusSearch", {"I"},
                        "Landroid/view/View;", search_args, 1, &next)) {
          VObject* next_view = reinterpret_cast<VObject*>(next.ref);
          if (next_view != nullptr && next_view != current) {
            Value moved{};
            if (CallVirtual(*vm_state, next_view, "requestFocus", {}, "Z",
                            nullptr, 0, &moved)) {
              if (moved.i != 0) status = "focus-moved";
            } else if (vm_state->HasPendingException()) {
              vm_state->ClearException();
            }
          }
        } else if (vm_state->HasPendingException()) {
          vm_state->ClearException();
        }
      }
    }
  }
  return "key action=" + std::to_string(source.action) +
         " code=" + std::to_string(source.key_code) + " -> " + status;
}

std::string DispatchGuestGenericMotion(
    VMState* vm_state, VObject* content,
    const session::GenericMotionEvent& source) {
  if (vm_state == nullptr || content == nullptr) {
    return "channel-ok generic-motion guest-session=absent";
  }
  Value args[5] = {};
  args[0].l = source.down_time;
  args[1].l = source.event_time;
  args[2].i = source.action;
  args[3].f = source.axes[0];
  args[4].f = source.axes[1];
  bool created = false;
  VObject* event = nestvm::runtime::NewLibObject(
      *vm_state, "Landroid/view/MotionEvent;", {"J", "J", "I", "F", "F"},
      args, 5, &created);
  if (event == nullptr || !created) return "generic-motion-alloc-failed";
  SetMotionInt(event, "mMetaState", source.meta_state);
  SetMotionInt(event, "mSource", source.source);
  SetMotionInt(event, "mFlags", source.flags);
  SetMotionFloats(event, "mAxes", source.axes, 64);
  Value event_arg{};
  event_arg.ref = reinterpret_cast<ObjHeader*>(event);
  VObject* target = vm_state->guest.view.focused_view != nullptr
                        ? vm_state->guest.view.focused_view
                        : content;
  std::string status = "unhandled";
  for (int depth = 0; target != nullptr && depth < 64; ++depth) {
    Value handled{};
    if (!CallVirtual(*vm_state, target, "dispatchGenericMotionEvent",
                     {"Landroid/view/MotionEvent;"}, "Z", &event_arg, 1,
                     &handled)) {
      if (vm_state->HasPendingException()) vm_state->ClearException();
      break;
    }
    if (handled.i != 0) {
      status = "handled";
      break;
    }
    VField* parent_field = FindInstanceField(target->klass, "mParent");
    target = parent_field == nullptr
                 ? nullptr
                 : reinterpret_cast<VObject*>(
                       GetRefField(target, parent_field->offset));
  }
  return "generic-motion action=" + std::to_string(source.action) +
         " source=" + std::to_string(source.source) + " -> " + status;
}


}  // namespace nestvm::bridge
