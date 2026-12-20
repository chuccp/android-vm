#include "bridge/ui_bridge_input.h"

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
#include "core/framework_builtins.h"
#include "core/session_data.h"
#include "core/builtins_api/unsafe.h"
#include "core/framework_api/view.h"
#include "core/lib_object_factory.h"
#include "model/object_access.h"
#include "runtime_session/session_state.h"

namespace dexvm::bridge {

namespace session = dexvm::session;
using dexvm::runtime::CallVirtual;
using dexvm::runtime::object_access::FindInstanceField;
using dexvm::runtime::object_access::GetArrRef;
using dexvm::runtime::object_access::GetIField;
using dexvm::runtime::object_access::GetRefField;
using dexvm::runtime::GuestFlingState;
using dexvm::runtime::ObjHeader;
using dexvm::runtime::object_access::SetIField;
using dexvm::runtime::VArray;
using dexvm::runtime::VClass;
using dexvm::runtime::VField;
using dexvm::runtime::VMState;
using dexvm::runtime::VObject;
using dexvm::runtime::Value;

namespace {

struct OverscrollSessionState {
  std::mutex mu;
  bool has_overscroll = false;
  uint32_t overscroll_object_id = 0;
  int32_t overscroll_x = 0;
  int32_t overscroll_y = 0;
};
inline OverscrollSessionState& OverscrollState() {
  return dexvm::runtime::SessionData<OverscrollSessionState>();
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

bool TouchOrigin(VObject* root, VObject* target, float* out_x, float* out_y) {
  std::vector<VObject*> chain;
  VObject* current = target;
  for (int depth = 0; current != nullptr && depth < 128; ++depth) {
    chain.push_back(current);
    if (current == root) break;
    VField* parent_field = FindInstanceField(current->klass, "mParent");
    current = parent_field == nullptr
                  ? nullptr
                  : reinterpret_cast<VObject*>(GetRefField(current, parent_field->offset));
  }
  if (chain.empty() || chain.back() != root) return false;
  float x = 0.0f;
  float y = 0.0f;
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    VObject* view = *it;
    x += TouchViewInt(view, "mLeft") + TouchViewFloat(view, "mTranslationX");
    y += TouchViewInt(view, "mTop") + TouchViewFloat(view, "mTranslationY");
    if (it + 1 != chain.rend()) {
      x -= TouchScrollValue(view, "mScrollX");
      y -= TouchScrollValue(view, "mScrollY");
    }
  }
  *out_x = x;
  *out_y = y;
  return true;
}

bool TouchViewBool(VObject* view, const char* name) {
  if (view == nullptr) return false;
  VField* field = FindInstanceField(view->klass, name);
  if (field == nullptr) return false;
  uint64_t slot = 0;
  std::memcpy(&slot, view->field_data() + field->offset, sizeof(slot));
  return (slot & 0xFFu) != 0;
}

bool TouchViewHasRef(VObject* view, const char* name) {
  if (view == nullptr) return false;
  VField* field = FindInstanceField(view->klass, name);
  return field != nullptr && GetRefField(view, field->offset) != nullptr;
}

bool IsTouchableGuestView(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  if (TouchViewBool(view, "mClickable") || TouchViewBool(view, "mLongClickable") ||
      TouchViewBool(view, "mContextClickable")) {
    return true;
  }
  if (TouchViewHasRef(view, "mOnTouchListener") ||
      TouchViewHasRef(view, "mOnClickListener") ||
      TouchViewHasRef(view, "mOnLongClickListener") ||
      TouchViewHasRef(view, "mOnContextClickListener")) {
    return true;
  }
  for (VClass* klass = view->klass; klass != nullptr; klass = klass->super_class) {
    const std::string& name = klass->descriptor;
    if (name.find("RecyclerView") != std::string::npos ||
        name.find("ScrollView") != std::string::npos ||
        name.find("ListView") != std::string::npos ||
        name.find("GridView") != std::string::npos ||
        name.find("ViewPager") != std::string::npos ||
        name.find("WebView") != std::string::npos ||
        name.find("EditText") != std::string::npos ||
        name.find("AutoCompleteTextView") != std::string::npos ||
        name.find("SeekBar") != std::string::npos ||
        name.find("RatingBar") != std::string::npos ||
        name.find("Switch") != std::string::npos ||
        name.find("CheckBox") != std::string::npos ||
        name.find("RadioButton") != std::string::npos ||
        name.find("SurfaceView") != std::string::npos ||
        name.find("TextureView") != std::string::npos) {
      return true;
    }
  }
  return false;
}

bool HitGuestView(VMState& state, VObject* view, float parent_x, float parent_y,
                  float x, float y, TouchHit* hit, VObject** fallback = nullptr,
                  float* fallback_x = nullptr, float* fallback_y = nullptr) {
  if (view == nullptr || TouchViewInt(view, "mVisibility") != 0) return false;
  const float left = parent_x + TouchViewInt(view, "mLeft") +
                     TouchViewFloat(view, "mTranslationX");
  const float top = parent_y + TouchViewInt(view, "mTop") +
                    TouchViewFloat(view, "mTranslationY");
  const float right = left + TouchViewInt(view, "mRight") - TouchViewInt(view, "mLeft");
  const float bottom = top + TouchViewInt(view, "mBottom") - TouchViewInt(view, "mTop");
  if (x < left || y < top || x >= right || y >= bottom) return false;

  VField* children_field = FindInstanceField(view->klass, "mChildren");
  if (children_field != nullptr) {
    // A view's own scroll offsets its content, not the view's own bounds.
    // Passing the un-scrolled origin to children keeps a scrolled container
    // (for example ScrollView) hit-testable after the content moves.
    const float child_parent_x = left - TouchScrollValue(view, "mScrollX");
    const float child_parent_y = top - TouchScrollValue(view, "mScrollY");
    VArray* children =
        reinterpret_cast<VArray*>(GetRefField(view, children_field->offset));
    if (children != nullptr) {
      for (int32_t i = children->length - 1; i >= 0; --i) {
        VObject* child = reinterpret_cast<VObject*>(GetArrRef(children, i));
        if (HitGuestView(state, child, child_parent_x, child_parent_y,
                         x, y, hit, fallback, fallback_x, fallback_y)) return true;
      }
    }
  }
  if (!IsTouchableGuestView(view)) {
    // Android ViewGroup dispatch still offers unhandled touches to the
    // view itself, whose onTouchEvent may consume them without the view
    // flags considered by IsTouchableGuestView. Keep the deepest in-bounds
    // view as a fallback so custom drawn widgets remain reachable.
    if (fallback != nullptr && *fallback == nullptr) {
      *fallback = view;
      if (fallback_x != nullptr) *fallback_x = x - left;
      if (fallback_y != nullptr) *fallback_y = y - top;
    }
    return false;
  }
  hit->view = view;
  hit->local_x = x - left;
  hit->local_y = y - top;
  return true;
}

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
  VObject* event = dexvm::runtime::NewLibObject(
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
                static_cast<dexvm::runtime::VString*>(value)->ToModifiedUtf8();
          }
          break;
        }
      }
      __android_log_print(ANDROID_LOG_INFO, "DexVmTouch",
                          "dispatch failed: %s", message.c_str());
    }
#endif
    if (state.HasPendingException()) state.ClearException();
    return "touch-dispatch-error";
  }
  return handled.i != 0 ? "handled" : "unhandled";
}

bool InterceptTouchTo(VMState& state, VObject* view,
                      const session::TouchEvent& source, float local_x,
                      float local_y) {
  Value args[5] = {};
  args[0].l = source.down_time;
  args[1].l = source.event_time;
  args[2].i = source.action;
  args[3].f = local_x;
  args[4].f = local_y;
  bool created = false;
  VObject* event = dexvm::runtime::NewLibObject(
      state, "Landroid/view/MotionEvent;", {"J", "J", "I", "F", "F"}, args,
      5, &created);
  if (event == nullptr || !created) return false;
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
  Value event_arg{};
  event_arg.ref = reinterpret_cast<ObjHeader*>(event);
  Value handled{};
  if (!CallVirtual(state, view, "onInterceptTouchEvent",
                   {"Landroid/view/MotionEvent;"}, "Z", &event_arg, 1,
                   &handled)) {
    if (state.HasPendingException()) state.ClearException();
    return false;
  }
  return handled.i != 0;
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

VObject* ScrollGuestAncestors(VMState& state, VObject* target, float dx, float dy,
                              bool* overscrolled) {
  float remaining_x = -dx;
  float remaining_y = -dy;
  VObject* scrollable = nullptr;
  for (VObject* current = target; current != nullptr;) {
    bool horizontal = false;
    if (IsScrollableGuestView(current, &horizontal)) {
      if (scrollable == nullptr) scrollable = current;
      if (std::abs(remaining_x) >= 8.0f || std::abs(remaining_y) >= 8.0f) {
        state.guest.view_overscroll.erase(current);
        VField* scroll_x = FindInstanceField(current->klass, "mScrollX");
        VField* scroll_y = FindInstanceField(current->klass, "mScrollY");
        const int32_t before_x =
            scroll_x == nullptr ? 0 : std::max(0, GetIField(current, scroll_x->offset));
        const int32_t before_y =
            scroll_y == nullptr ? 0 : std::max(0, GetIField(current, scroll_y->offset));
        Value args[2] = {};
        args[0].i = horizontal ? static_cast<int32_t>(std::lround(remaining_x)) : 0;
        args[1].i = horizontal ? 0 : static_cast<int32_t>(std::lround(remaining_y));
        if (!CallVirtual(state, current, "scrollBy", {"I", "I"}, "V", args, 2,
                         nullptr)) {
          if (state.HasPendingException()) state.ClearException();
        } else {
          const int32_t after_x =
              scroll_x == nullptr ? before_x : std::max(0, GetIField(current, scroll_x->offset));
          const int32_t after_y =
              scroll_y == nullptr ? before_y : std::max(0, GetIField(current, scroll_y->offset));
          if (horizontal) {
            remaining_x -= static_cast<float>(after_x - before_x);
          } else {
            remaining_y -= static_cast<float>(after_y - before_y);
          }
          const float pending = horizontal ? remaining_x : remaining_y;
          if (std::abs(pending) >= 1.0f) {
            if (overscrolled != nullptr) *overscrolled = true;
            StoreGuestOverscroll(
                state, current, horizontal ? static_cast<int32_t>(std::lround(pending)) : 0,
                horizontal ? 0 : static_cast<int32_t>(std::lround(pending)));
#if defined(__ANDROID__)
            __android_log_print(ANDROID_LOG_DEBUG, "DexVmOverscroll",
                                "view=%p horizontal=%d pending=%.1f",
                                static_cast<void*>(current), horizontal ? 1 : 0,
                                pending);
#endif
            Value over[9] = {};
            const int32_t delta = static_cast<int32_t>(std::lround(pending));
            const int32_t current_scroll = horizontal ? after_x : after_y;
            over[0].i = horizontal ? delta : 0;
            over[1].i = horizontal ? 0 : delta;
            over[2].i = horizontal ? current_scroll : 0;
            over[3].i = horizontal ? 0 : current_scroll;
            over[4].i = horizontal ? std::abs(delta) + 1 : 0;
            over[5].i = horizontal ? 0 : std::abs(delta) + 1;
            over[6].i = 48;
            over[7].i = 48;
            over[8].i = 1;
            if (!CallVirtual(state, current, "overScrollBy",
                             {"I", "I", "I", "I", "I", "I", "I", "I", "Z"},
                             "Z", over, 9, nullptr) &&
                state.HasPendingException()) {
              state.ClearException();
            }
            if (state.guest.view_overscroll.find(current) ==
                state.guest.view_overscroll.end()) {
              bool over_ok = false;
              dexvm::runtime::ViewOverScrollBy(
                  state, current, over, 9, &over_ok);
            }
          }
        }
      }
    }
    VField* parent_field = FindInstanceField(current->klass, "mParent");
    current = parent_field == nullptr
                  ? nullptr
                  : reinterpret_cast<VObject*>(GetRefField(current, parent_field->offset));
  }
  return scrollable;
}

}  // namespace

std::string DispatchGuestTouchEvent(VMState* vm_state, VObject* content,
                                    const session::TouchEvent& event) {
  if (vm_state == nullptr || content == nullptr || event.pointer_count <= 0) {
    return "channel-ok touch guest-session=absent";
  }
  VMState& state = *vm_state;
  const int32_t action = event.action & 0xff;
  VObject* gesture_target = state.guest.pointer_target;
  VObject* target = state.guest.pointer_target;
  float local_x = state.guest.pointer_target_x;
  float local_y = state.guest.pointer_target_y;
  bool overscrolled = false;
  if (state.guest.pointer_capture_view != nullptr) {
    target = state.guest.pointer_capture_view;
    float capture_x = 0.0f;
    float capture_y = 0.0f;
    if (TouchOrigin(content, target, &capture_x, &capture_y)) {
      local_x = event.xs[0] - capture_x;
      local_y = event.ys[0] - capture_y;
    }
  }
  if (state.guest.pointer_capture_view == nullptr &&
      (action == 0 || target == nullptr)) {
    TouchHit hit;
    VObject* fallback = nullptr;
    float fallback_x = 0.0f;
    float fallback_y = 0.0f;
    if (!HitGuestView(state, content, 0.0f, 0.0f, event.xs[0], event.ys[0], &hit,
                      &fallback, &fallback_x, &fallback_y)) {
      if (fallback == nullptr) return "touch-miss";
      hit.view = fallback;
      hit.local_x = fallback_x;
      hit.local_y = fallback_y;
    }
    target = hit.view;
    local_x = hit.local_x;
    local_y = hit.local_y;
  }
  if (action == 0) {
    dexvm::runtime::NoteUserInputForForeground();
    state.guest.view_overscroll.clear();
    state.guest.overscroll_age_ms = -1;
    state.guest.overscroll_snapshot_seen = false;
    state.guest.pointer_velocity_x = 0.0f;
    state.guest.pointer_velocity_y = 0.0f;
    state.guest.pointer_last_event_time = event.event_time;
    state.guest.pointer_down_global_x = event.xs[0];
    state.guest.pointer_down_global_y = event.ys[0];
  } else if (action == 2 && event.event_time > state.guest.pointer_last_event_time) {
    const int64_t dt = event.event_time - state.guest.pointer_last_event_time;
    const float inst_x =
        (event.xs[0] - state.guest.pointer_last_global_x) * 1000.0f / dt;
    const float inst_y =
        (event.ys[0] - state.guest.pointer_last_global_y) * 1000.0f / dt;
    state.guest.pointer_velocity_x =
        state.guest.pointer_velocity_x * 0.7f + inst_x * 0.3f;
    state.guest.pointer_velocity_y =
        state.guest.pointer_velocity_y * 0.7f + inst_y * 0.3f;
    state.guest.pointer_last_event_time = event.event_time;
  }
  if (action == 2 && state.guest.pointer_target != nullptr) {
    ScrollGuestAncestors(state, state.guest.pointer_target,
                         event.xs[0] - state.guest.pointer_last_global_x,
                         event.ys[0] - state.guest.pointer_last_global_y,
                         &overscrolled);
  }

  if (state.guest.pointer_capture_view == nullptr &&
      (action == 0 || action == 2)) {
    std::vector<VObject*> chain;
    VObject* current = target;
    for (int depth = 0; current != nullptr && depth < 128; ++depth) {
      chain.push_back(current);
      if (current == content) break;
      VField* parent_field = FindInstanceField(current->klass, "mParent");
      current = parent_field == nullptr
                    ? nullptr
                    : reinterpret_cast<VObject*>(
                          GetRefField(current, parent_field->offset));
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
      VObject* parent = *it;
      if (parent == target ||
          FindInstanceField(parent->klass, "mChildren") == nullptr) {
        continue;
      }
      float origin_x = 0.0f;
      float origin_y = 0.0f;
      if (!TouchOrigin(content, parent, &origin_x, &origin_y)) continue;
      if (InterceptTouchTo(state, parent, event, event.xs[0] - origin_x,
                           event.ys[0] - origin_y)) {
        target = parent;
        local_x = event.xs[0] - origin_x;
        local_y = event.ys[0] - origin_y;
        break;
      }
    }
  }

  VObject* dispatch_target = target;
  std::string status;
  std::string first_status;
  for (int depth = 0; dispatch_target != nullptr && depth < 64; ++depth) {
    status = DispatchTouchTo(state, dispatch_target, event, local_x, local_y);
    if (depth == 0) first_status = status;
    if (status == "handled") {
      target = dispatch_target;
      break;
    }
    VField* parent_field = FindInstanceField(dispatch_target->klass, "mParent");
    VObject* parent = parent_field == nullptr
                          ? nullptr
                          : reinterpret_cast<VObject*>(
                                GetRefField(dispatch_target, parent_field->offset));
    if (parent == nullptr) break;
    dispatch_target = parent;
    float origin_x = 0.0f;
    float origin_y = 0.0f;
    if (TouchOrigin(content, dispatch_target, &origin_x, &origin_y)) {
      local_x = event.xs[0] - origin_x;
      local_y = event.ys[0] - origin_y;
    }
  }
  VObject* activation_target = gesture_target;
  if (action == 1 && activation_target == nullptr) {
    TouchHit activation_hit;
    VObject* fallback = nullptr;
    float fallback_x = 0.0f;
    float fallback_y = 0.0f;
    if (HitGuestView(state, content, 0.0f, 0.0f, event.xs[0], event.ys[0],
                     &activation_hit, &fallback, &fallback_x, &fallback_y)) {
      activation_target = activation_hit.view;
    } else if (fallback != nullptr) {
      activation_target = fallback;
    }
  }
  if (action == 1 && activation_target != nullptr &&
      (first_status != "handled" || IsHostBackedView(activation_target)) &&
      std::hypot(event.xs[0] - state.guest.pointer_down_global_x,
                 event.ys[0] - state.guest.pointer_down_global_y) <= 16.0f &&
      dexvm::bridge::HasGuestClickListener(state, activation_target)) {
    // Host-backed widgets can consume DOWN in their reflected onTouchEvent but
    // leave UP to the scene root. Complete the guest activation explicitly.
    const uint32_t activation_id =
        GuestObjectIdForView(state, activation_target);
    if (activation_id != 0) {
      InjectGuestObjectClick(&state, activation_id);
    } else {
      DispatchGuestClickForView(&state, activation_target);
    }
  }

  if (action == 0) {
    state.guest.pointer_target = target;
    state.guest.pointer_target_x = local_x;
    state.guest.pointer_target_y = local_y;
    state.guest.pointer_handled = status == "handled";
    state.guest.pointer_down_time = event.down_time;
  } else if (action == 1 || action == 3) {
    state.guest.overscroll_age_ms =
        state.guest.view_overscroll.empty() ? -1 : 0;
    if (action == 1 && state.guest.pointer_target != nullptr &&
        std::hypot(state.guest.pointer_velocity_x,
                   state.guest.pointer_velocity_y) > 800.0f) {
      bool horizontal = false;
      for (VObject* current = state.guest.pointer_target; current != nullptr;) {
        if (IsScrollableGuestView(current, &horizontal)) {
          state.guest.active_flings.push_back(GuestFlingState{
              current, state.guest.pointer_velocity_x,
              state.guest.pointer_velocity_y, 0});
          break;
        }
        VField* parent_field = FindInstanceField(current->klass, "mParent");
        current = parent_field == nullptr
                      ? nullptr
                      : reinterpret_cast<VObject*>(
                            GetRefField(current, parent_field->offset));
      }
    }
    state.guest.pointer_target = nullptr;
    state.guest.pointer_target_x = 0.0f;
    state.guest.pointer_target_y = 0.0f;
    state.guest.pointer_handled = false;
    state.guest.pointer_velocity_x = 0.0f;
    state.guest.pointer_velocity_y = 0.0f;
  }
  state.guest.pointer_last_global_x = event.xs[0];
  state.guest.pointer_last_global_y = event.ys[0];
  uint32_t target_id = 0;
  target_id = GuestObjectIdForView(state, target);
  return "touch action=" + std::to_string(action) + " pointers=" +
         std::to_string(event.pointer_count) + " target=" + std::to_string(target_id) +
         " -> " + status + (overscrolled ? " over=1" : "");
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
  if (vm_state->guest.overscroll_snapshot_seen &&
      vm_state->guest.overscroll_age_ms >= 0) {
    vm_state->guest.overscroll_age_ms += static_cast<int32_t>(elapsed_ms);
    if (vm_state->guest.overscroll_age_ms >= 400) {
      vm_state->guest.view_overscroll.clear();
      vm_state->guest.overscroll_age_ms = -1;
      vm_state->guest.overscroll_snapshot_seen = false;
      vm_state->guest.layout_requested = true;
    }
  }
  auto& flings = vm_state->guest.active_flings;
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
    vm_state->guest.view_overscroll.erase(fling.view);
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
        if (vm_state->guest.view_overscroll.find(fling.view) ==
            vm_state->guest.view_overscroll.end()) {
          bool over_ok = false;
          dexvm::runtime::ViewOverScrollBy(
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
      if (vm_state->guest.view_overscroll.find(fling.view) !=
          vm_state->guest.view_overscroll.end()) {
        vm_state->guest.overscroll_age_ms = 0;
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
  VObject* event = dexvm::runtime::NewLibObject(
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
    return vm_state->guest.focused_view;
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
      dexvm::runtime::SetPendingActivityFinish(*vm_state, activity);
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
  VObject* event = dexvm::runtime::NewLibObject(
      *vm_state, "Landroid/view/MotionEvent;", {"J", "J", "I", "F", "F"},
      args, 5, &created);
  if (event == nullptr || !created) return "generic-motion-alloc-failed";
  SetMotionInt(event, "mMetaState", source.meta_state);
  SetMotionInt(event, "mSource", source.source);
  SetMotionInt(event, "mFlags", source.flags);
  SetMotionFloats(event, "mAxes", source.axes, 64);
  Value event_arg{};
  event_arg.ref = reinterpret_cast<ObjHeader*>(event);
  VObject* target = vm_state->guest.focused_view != nullptr
                        ? vm_state->guest.focused_view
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


}  // namespace dexvm::bridge
